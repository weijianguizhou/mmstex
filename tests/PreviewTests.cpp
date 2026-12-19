#include "preview/PdfLayout.h"
#include "preview/PdfPageCache.h"
#include "preview/PreviewClient.h"
#include "preview/PreviewProtocol.h"
#include "preview/SyncTex.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>

using namespace mmstex::preview;
using namespace mmstex::synctex;
namespace pdf = mmstex::pdf;

namespace {

QByteArray bigEndian32(quint32 value)
{
    QByteArray bytes(4, '\0');
    bytes[0] = static_cast<char>((value >> 24) & 0xff);
    bytes[1] = static_cast<char>((value >> 16) & 0xff);
    bytes[2] = static_cast<char>((value >> 8) & 0xff);
    bytes[3] = static_cast<char>(value & 0xff);
    return bytes;
}

ViewBox makeBox(int page, double x, double y, double h, double v,
                double width = 40.0, double height = 10.0)
{
    ViewBox box;
    box.page = page;
    box.x = x;
    box.y = y;
    box.h = h;
    box.v = v;
    box.width = width;
    box.height = height;
    return box;
}

bool sameFile(const QString &a, const QString &b)
{
    const QFileInfo infoA(a);
    const QFileInfo infoB(b);
    const QString canonA = infoA.canonicalFilePath();
    const QString canonB = infoB.canonicalFilePath();
    return QString::compare(QDir::cleanPath(canonA.isEmpty() ? infoA.absoluteFilePath() : canonA),
                            QDir::cleanPath(canonB.isEmpty() ? infoB.absoluteFilePath() : canonB),
                            Qt::CaseInsensitive)
           == 0;
}

QSet<int> setOf(const QList<int> &values)
{
    QSet<int> result;
    for (int value : values)
        result.insert(value);
    return result;
}

QString previewHelperCandidate()
{
    const QString fromEnv = qEnvironmentVariable("MMSTEX_PREVIEW_HELPER");
    if (!fromEnv.isEmpty())
        return QDir::cleanPath(fromEnv);
    return QDir(QCoreApplication::applicationDirPath())
        .filePath(QStringLiteral("preview/MMSTexPreview.exe"));
}

} // namespace

class PreviewTests final : public QObject {
    Q_OBJECT

private slots:
    void frameCodecRoundTrip();
    void frameCodecPartialAndMultiple();
    void frameCodecErrors();

    void parseViewOutputRecords();
    void parseEditOutputAndNormalize();
    void resolveForwardLineExactHit();
    void resolveForwardLineUpwardFallbackWithGeometryCache();
    void resolveForwardLineDownwardFallback();
    void resolveForwardLineNoHitWithinWindow();
    void resolveForwardLineRejectsUnusableBoxes();
    void forwardSearchValidationErrors();
    void reverseSearchValidationErrors();

    void layoutScales();
    void layoutPagesAndCoordinates();

    void pageCacheAccounting();
    void pageCacheEvictionOrder();
    void pageCacheKeepsVisibleAndProtected();

    void helperIntegration();
    void multiFileSyncTexIntegration();
};

void PreviewTests::frameCodecRoundTrip()
{
    QJsonObject header;
    header.insert(QStringLiteral("type"), QStringLiteral("renderPageResult"));
    header.insert(QStringLiteral("requestId"), 7);
    const QByteArray payload("abc\0def", 7);
    const QByteArray bytes = encodeFrame(header, payload);

    QVector<Frame> frames;
    QString error;
    QVERIFY(decodeFrames(bytes, &frames, &error));
    QVERIFY(error.isEmpty());
    QCOMPARE(frames.size(), 1);
    QCOMPARE(frames.at(0).header.value(QStringLiteral("type")).toString(),
             QStringLiteral("renderPageResult"));
    QCOMPARE(frames.at(0).header.value(QStringLiteral("requestId")).toInt(), 7);
    QCOMPARE(frames.at(0).payload, payload);
}

void PreviewTests::frameCodecPartialAndMultiple()
{
    QJsonObject first;
    first.insert(QStringLiteral("type"), QStringLiteral("pdfLoaded"));
    QJsonObject second;
    second.insert(QStringLiteral("type"), QStringLiteral("renderPageResult"));
    const QByteArray stream = encodeFrame(first, QByteArrayLiteral("one"))
                              + encodeFrame(second, QByteArrayLiteral("two"));

    FrameDecoder decoder;
    QVector<Frame> decoded;
    QString error;
    for (int offset = 0; offset < stream.size(); offset += 3) {
        decoder.append(stream.mid(offset, 3));
        Frame frame;
        while (decoder.next(&frame, &error)) {
            QVERIFY(error.isEmpty());
            decoded.append(frame);
        }
        if (!error.isEmpty())
            break;
    }
    QVERIFY(error.isEmpty());
    QCOMPARE(decoded.size(), 2);
    QCOMPARE(decoded.at(0).header.value(QStringLiteral("type")).toString(),
             QStringLiteral("pdfLoaded"));
    QCOMPARE(decoded.at(0).payload, QByteArrayLiteral("one"));
    QCOMPARE(decoded.at(1).header.value(QStringLiteral("type")).toString(),
             QStringLiteral("renderPageResult"));
    QCOMPARE(decoded.at(1).payload, QByteArrayLiteral("two"));
    QCOMPARE(decoder.bufferedBytes(), 0);
}

void PreviewTests::frameCodecErrors()
{
    QString error;

    FrameDecoder oversized;
    oversized.append(bigEndian32(kMaxHeaderBytes + 1) + bigEndian32(0));
    QVERIFY(!oversized.next(nullptr, &error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(oversized.bufferedBytes(), 0);

    error.clear();
    FrameDecoder hugePayload;
    hugePayload.append(bigEndian32(2) + bigEndian32(kMaxPayloadBytes + 1)
                       + QByteArrayLiteral("{}"));
    QVERIFY(!hugePayload.next(nullptr, &error));
    QVERIFY(!error.isEmpty());

    error.clear();
    FrameDecoder badJson;
    badJson.append(bigEndian32(4) + bigEndian32(0) + QByteArrayLiteral("nope"));
    QVERIFY(!badJson.next(nullptr, &error));
    QVERIFY(!error.isEmpty());

    error.clear();
    FrameDecoder zeroHeader;
    zeroHeader.append(bigEndian32(0) + bigEndian32(0));
    QVERIFY(!zeroHeader.next(nullptr, &error));
    QVERIFY(!error.isEmpty());

    QJsonObject header;
    header.insert(QStringLiteral("type"), QStringLiteral("ping"));
    const QByteArray full = encodeFrame(header);
    error.clear();
    QVERIFY(!decodeFrames(full.left(4), nullptr, &error));
    QVERIFY(!error.isEmpty());

    QVector<Frame> frames;
    QVERIFY(decodeFrames(full + full, &frames, nullptr));
    QCOMPARE(frames.size(), 2);
}

void PreviewTests::parseViewOutputRecords()
{
    const QString output = QStringLiteral(
        "SyncTeX result begin\n"
        "Output:pdf_document\n"
        "Page:1\n"
        "x:133.7\n"
        "y:150.2\n"
        "h:140.0\n"
        "v:158.0\n"
        "W:45.5\n"
        "H:12.5\n"
        "Output:pdf_document\n"
        "Page:2\n"
        "x:10.0\n"
        "y:20.0\n"
        "h:10.0\n"
        "v:20.0\n"
        "W:30.0\n"
        "H:0.0\n"
        "SyncTeX result end\n"
        "SyncTeX result begin\n"
        "Output:pdf_document\n"
        "Page:2\n"
        "x:50.0\n"
        "y:60.0\n"
        "h:51.0\n"
        "v:62.0\n"
        "W:20.0\n"
        "H:8.0\n"
        "SyncTeX result end\n");
    const QVector<ViewBox> boxes = parseViewOutput(output);
    QCOMPARE(boxes.size(), 3);
    QCOMPARE(boxes.at(0).page, 1);
    QCOMPARE(boxes.at(0).x, 133.7);
    QCOMPARE(boxes.at(0).y, 150.2);
    QCOMPARE(boxes.at(0).h, 140.0);
    QCOMPARE(boxes.at(0).v, 158.0);
    QCOMPARE(boxes.at(0).width, 45.5);
    QCOMPARE(boxes.at(0).height, 12.5);
    QVERIFY(boxes.at(0).isUsable());
    QCOMPARE(boxes.at(1).page, 2);
    QVERIFY(!boxes.at(1).isUsable());
    QCOMPARE(boxes.at(2).page, 2);
    QVERIFY(boxes.at(2).isUsable());

    QCOMPARE(boxes.at(0).geometryKey(), boxes.at(0).geometryKey());
    QVERIFY(!boxes.at(0).sameGeometryAs(boxes.at(2)));
    QVERIFY(!boxes.at(0).sameGeometryAs(makeBox(1, 133.7, 150.2, 140.0, 158.0, 45.5, 12.6)));

    QVERIFY(parseViewOutput(QStringLiteral("no results here")).isEmpty());
}

void PreviewTests::parseEditOutputAndNormalize()
{
    const QString baseDir = QStringLiteral("C:/proj");
    const QString output = QStringLiteral(
        "SyncTeX result begin\n"
        "Output:pdf_document\n"
        "Input:./chapters/ch1.tex\n"
        "Line:42\n"
        "Column:-1\n"
        "SyncTeX result end\n");
    const EditResult edit = parseEditOutput(output, baseDir);
    QVERIFY(edit.valid);
    QCOMPARE(edit.line, 42);
    QCOMPARE(edit.column, -1);
    QVERIFY(sameFile(edit.input, QDir(baseDir).filePath(QStringLiteral("chapters/ch1.tex"))));

    const QString absolute = QStringLiteral(
        "SyncTeX result begin\n"
        "Input:C:\\work\\paper\\main.tex\n"
        "Line:7\n"
        "Column:3\n"
        "SyncTeX result end\n");
    const EditResult editAbs = parseEditOutput(absolute, baseDir);
    QVERIFY(editAbs.valid);
    QCOMPARE(editAbs.line, 7);
    QCOMPARE(editAbs.column, 3);
    QVERIFY(sameFile(editAbs.input, QStringLiteral("C:/work/paper/main.tex")));

    QVERIFY(!parseEditOutput(QStringLiteral("garbage"), baseDir).valid);
    QVERIFY(!parseEditOutput(QStringLiteral(
                                 "SyncTeX result begin\nInput:main.tex\nLine:0\n"
                                 "SyncTeX result end\n"),
                             baseDir)
                 .valid);

    const QString multiple = QStringLiteral(
        "SyncTeX result begin\n"
        "Output:main.pdf\nInput:main.tex\nLine:4\nColumn:-1\n"
        "Output:main.pdf\nInput:main.tex\nLine:5\nColumn:-1\n"
        "SyncTeX result end\n");
    const QVector<EditResult> edits = parseEditOutputs(multiple, baseDir);
    QCOMPARE(edits.size(), 2);
    QCOMPARE(edits.at(0).line, 4);
    QCOMPARE(edits.at(1).line, 5);
    QCOMPARE(parseEditOutput(multiple, baseDir).line, 5);

    QCOMPARE(normalizeInputPath(QStringLiteral("./a/./b.tex"), baseDir),
             QDir::toNativeSeparators(QDir::cleanPath(QDir(baseDir).filePath(QStringLiteral("a/b.tex")))));
    QVERIFY(normalizeInputPath(QString(), baseDir).isEmpty());
}

void PreviewTests::resolveForwardLineExactHit()
{
    const ViewBox hit = makeBox(1, 100.0, 200.0, 100.0, 200.0);
    int queries = 0;
    int checks = 0;
    int queriedLine = -1;
    const ForwardOutcome outcome = resolveForwardLine(
        10,
        [&](int line) {
            ++queries;
            queriedLine = line;
            return QVector<ViewBox>{hit};
        },
        [&](const ViewBox &box) {
            ++checks;
            return QVector<int>{box.sameGeometryAs(hit) ? 10 : -1};
        });
    QVERIFY(outcome.valid);
    QCOMPARE(outcome.queriedLine, 10);
    QCOMPARE(outcome.hit.geometryKey(), hit.geometryKey());
    QCOMPARE(queries, 1);
    QCOMPARE(queriedLine, 10);
    QCOMPARE(checks, 1);
}

void PreviewTests::resolveForwardLineUpwardFallbackWithGeometryCache()
{
    const ViewBox previousLineBox = makeBox(1, 80.0, 120.0, 80.0, 120.0);
    QVector<int> queried;
    int checks = 0;
    const ForwardOutcome outcome = resolveForwardLine(
        5,
        [&](int line) {
            queried.append(line);
            if (line == 5 || line == 4)
                return QVector<ViewBox>{previousLineBox};
            return QVector<ViewBox>();
        },
        [&](const ViewBox &) {
            ++checks;
            return QVector<int>{4};
        });
    QVERIFY(outcome.valid);
    QCOMPARE(outcome.queriedLine, 4);
    QCOMPARE(outcome.hit.geometryKey(), previousLineBox.geometryKey());
    QCOMPARE(queried, QVector<int>({5, 4}));
    // The blank line 5 and the real line 4 return the same geometry; the
    // validation result is cached by geometry key.
    QCOMPARE(checks, 1);
}

void PreviewTests::resolveForwardLineDownwardFallback()
{
    const ViewBox nextLineBox = makeBox(1, 60.0, 90.0, 60.0, 90.0);
    QVector<int> queried;
    const ForwardOutcome outcome = resolveForwardLine(
        5,
        [&](int line) {
            queried.append(line);
            if (line == 5 || line == 6)
                return QVector<ViewBox>{nextLineBox};
            return QVector<ViewBox>();
        },
        [&](const ViewBox &) { return QVector<int>{6}; });
    QVERIFY(outcome.valid);
    QCOMPARE(outcome.queriedLine, 6);
    QCOMPARE(queried, QVector<int>({5, 4, 3, 2, 1, 6}));
}

void PreviewTests::resolveForwardLineNoHitWithinWindow()
{
    QVector<int> queried;
    const ForwardOutcome outcome = resolveForwardLine(
        40,
        [&](int line) {
            queried.append(line);
            return QVector<ViewBox>();
        },
        [](const ViewBox &) { return QVector<int>{-1}; },
        2);
    QVERIFY(!outcome.valid);
    QCOMPARE(outcome.error, QStringLiteral("该位置没有对应的 PDF 内容"));
    QCOMPARE(queried, QVector<int>({40, 39, 38, 41, 42}));

    const ForwardOutcome invalid = resolveForwardLine(
        0, [](int) { return QVector<ViewBox>(); }, [](const ViewBox &) { return QVector<int>(); });
    QVERIFY(!invalid.valid);
    QCOMPARE(invalid.error, QStringLiteral("无效的行号"));
}

void PreviewTests::resolveForwardLineRejectsUnusableBoxes()
{
    const ViewBox unusable = makeBox(1, 10.0, 10.0, 10.0, 10.0, 20.0, 0.0);
    int checks = 0;
    const ForwardOutcome outcome = resolveForwardLine(
        3,
        [&](int) { return QVector<ViewBox>{unusable}; },
        [&](const ViewBox &) {
            ++checks;
            return QVector<int>{3};
        },
        1);
    QVERIFY(!outcome.valid);
    QCOMPARE(outcome.error, QStringLiteral("该位置没有对应的 PDF 内容"));
    QCOMPARE(checks, 0);
}

void PreviewTests::forwardSearchValidationErrors()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString base = temp.path();
    const QString missingBase = QDir(base).filePath(QStringLiteral("missing-dir"));
    const QString pdf = QDir(base).filePath(QStringLiteral("main.pdf"));
    const QString source = QDir(base).filePath(QStringLiteral("main.tex"));

    auto makeRequest = [&](const QString &baseDir, const QString &pdfFile,
                           const QString &sourceFile, int line) {
        ForwardRequest request;
        request.program = QStringLiteral("synctex.exe");
        request.baseDir = baseDir;
        request.pdfFile = pdfFile;
        request.sourceFile = sourceFile;
        request.line = line;
        return request;
    };

    ForwardOutcome outcome = forwardSearch(
        makeRequest(missingBase, pdf, source, 1));
    QVERIFY(!outcome.valid);
    QCOMPARE(outcome.error, QStringLiteral("项目目录不存在"));

    outcome = forwardSearch(makeRequest(base, pdf, source, 1));
    QVERIFY(!outcome.valid);
    QCOMPARE(outcome.error, QStringLiteral("找不到 PDF 文件，请先成功编译一次"));

    QFile pdfFile(pdf);
    QVERIFY(pdfFile.open(QIODevice::WriteOnly));
    pdfFile.write("%PDF-1.4\n");
    pdfFile.close();

    outcome = forwardSearch(makeRequest(base, pdf, source, 1));
    QVERIFY(!outcome.valid);
    QCOMPARE(outcome.error, QStringLiteral("找不到源文件"));

    QFile sourceFile(source);
    QVERIFY(sourceFile.open(QIODevice::WriteOnly));
    sourceFile.write("\\documentclass{article}\n");
    sourceFile.close();

    outcome = forwardSearch(makeRequest(base, pdf, source, 1));
    QVERIFY(!outcome.valid);
    QCOMPARE(outcome.error, QStringLiteral("未找到 SyncTeX 数据，请重新编译"));

    QFile synctexFile(QDir(base).filePath(QStringLiteral("main.synctex.gz")));
    QVERIFY(synctexFile.open(QIODevice::WriteOnly));
    synctexFile.write("not-a-real-synctex-file");
    synctexFile.close();

    ForwardRequest badCli = makeRequest(
        base, pdf, source, 1);
    badCli.program = QDir(base).filePath(QStringLiteral("no-such-synctex.exe"));
    outcome = forwardSearch(badCli, 0);
    QVERIFY(!outcome.valid);
    QVERIFY(outcome.error.contains(QStringLiteral("无法启动 synctex.exe")));
}

void PreviewTests::reverseSearchValidationErrors()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString base = temp.path();
    QString error;

    EditResult edit = reverseSearch(QStringLiteral("synctex.exe"), base,
                                    QDir(base).filePath(QStringLiteral("main.pdf")),
                                    0, 10.0, 10.0, &error);
    QVERIFY(!edit.valid);
    QCOMPARE(error, QStringLiteral("无效的 PDF 位置"));

    error.clear();
    edit = reverseSearch(QStringLiteral("synctex.exe"),
                         QDir(base).filePath(QStringLiteral("missing-dir")),
                         QDir(base).filePath(QStringLiteral("main.pdf")),
                         1, 10.0, 10.0, &error);
    QVERIFY(!edit.valid);
    QCOMPARE(error, QStringLiteral("项目目录不存在"));

    error.clear();
    edit = reverseSearch(QStringLiteral("synctex.exe"), base,
                         QDir(base).filePath(QStringLiteral("missing.pdf")),
                         1, 10.0, 10.0, &error);
    QVERIFY(!edit.valid);
    QCOMPARE(error, QStringLiteral("找不到 PDF 文件"));
}

void PreviewTests::layoutScales()
{
    QVERIFY(qFuzzyCompare(pdf::percentScale(100), 96.0 / 72.0));
    QVERIFY(qFuzzyCompare(pdf::percentScale(50), 48.0 / 72.0));
    QCOMPARE(pdf::scaleToPercent(pdf::percentScale(75)), 75);
    QCOMPARE(pdf::scaleToPercent(pdf::percentScale(200)), 200);
    QCOMPARE(pdf::scaleToPercent(0.0), 100);
    QVERIFY(qFuzzyCompare(pdf::percentScale(1600), pdf::kMaxScale));
    QVERIFY(qFuzzyCompare(pdf::percentScale(5), 0.05 * 96.0 / 72.0));
    QVERIFY(qFuzzyCompare(pdf::percentScale(1), pdf::percentScale(5)));

    QVERIFY(qFuzzyCompare(pdf::clampScale(0.0), 1.0));
    QVERIFY(qFuzzyCompare(pdf::clampScale(-2.0), 1.0));
    QVERIFY(qFuzzyCompare(pdf::clampScale(0.001), pdf::kMinScale));
    QVERIFY(qFuzzyCompare(pdf::clampScale(100.0), pdf::kMaxScale));

    QVERIFY(qFuzzyCompare(pdf::fitWidthScale(824.0, 600.0), 800.0 / 600.0));
    QVERIFY(qFuzzyCompare(pdf::fitWidthScale(1000.0, 500.0), 976.0 / 500.0));
    QVERIFY(qFuzzyCompare(pdf::fitWidthScale(0.0, 500.0), 1.0));
    QVERIFY(qFuzzyCompare(pdf::fitWidthScale(800.0, 0.0), 1.0));

    QVERIFY(qFuzzyCompare(pdf::fitPageScale(QSizeF(800.0, 600.0), QSizeF(600.0, 800.0)),
                          576.0 / 800.0));
    QVERIFY(qFuzzyCompare(pdf::fitPageScale(QSizeF(), QSizeF(600.0, 800.0)), 1.0));
}

void PreviewTests::layoutPagesAndCoordinates()
{
    const QVector<QSizeF> sizes = {QSizeF(600.0, 800.0), QSizeF(300.0, 400.0)};
    const QVector<QRectF> rects = pdf::layoutPages(sizes, 1.5);
    QCOMPARE(rects.size(), 2);
    QVERIFY(qFuzzyCompare(rects.at(0).x(), pdf::kMargin));
    QVERIFY(qFuzzyCompare(rects.at(0).y(), pdf::kMargin));
    QVERIFY(qFuzzyCompare(rects.at(0).width(), 900.0));
    QVERIFY(qFuzzyCompare(rects.at(0).height(), 1200.0));
    const double secondTop = pdf::kMargin + 1200.0 + pdf::kPageGap;
    QVERIFY(qFuzzyCompare(rects.at(1).x(), pdf::kMargin));
    QVERIFY(qFuzzyCompare(rects.at(1).y(), secondTop));
    QVERIFY(qFuzzyCompare(rects.at(1).width(), 450.0));
    QVERIFY(qFuzzyCompare(rects.at(1).height(), 600.0));

    const QSizeF content = pdf::contentSizeFor(rects);
    QVERIFY(qFuzzyCompare(content.width(), pdf::kMargin + 900.0 + pdf::kMargin));
    QVERIFY(qFuzzyCompare(content.height(),
                          secondTop + 600.0 + pdf::kMargin));
    QCOMPARE(pdf::contentSizeFor(QVector<QRectF>()), QSizeF(0.0, 0.0));
    QVERIFY(pdf::layoutPages(QVector<QSizeF>(), 1.0).isEmpty());

    const QRectF pageRect(12.0, 12.0, 600.0, 800.0);
    const QPointF offset(50.0, 100.0);
    const double scale = 2.0;
    const QRectF viewRect = pdf::pdfRectToViewport(QRectF(30.0, 40.0, 50.0, 20.0),
                                                   offset, pageRect, scale);
    QVERIFY(qFuzzyCompare(viewRect.x(), 22.0));
    QVERIFY(qFuzzyCompare(viewRect.y(), -8.0));
    QVERIFY(qFuzzyCompare(viewRect.width(), 100.0));
    QVERIFY(qFuzzyCompare(viewRect.height(), 40.0));

    const QPointF roundTrip = pdf::viewportToPdfPoint(viewRect.topLeft(), offset,
                                                      pageRect, scale);
    QVERIFY(qFuzzyCompare(roundTrip.x(), 30.0));
    QVERIFY(qFuzzyCompare(roundTrip.y(), 40.0));
    const QPointF bottomRight = pdf::viewportToPdfPoint(viewRect.bottomRight(),
                                                        offset, pageRect, scale);
    QVERIFY(qFuzzyCompare(bottomRight.x(), 80.0));
    QVERIFY(qFuzzyCompare(bottomRight.y(), 60.0));
    QCOMPARE(pdf::viewportToPdfPoint(QPointF(1.0, 2.0), offset, pageRect, 0.0),
             QPointF());
}

void PreviewTests::pageCacheAccounting()
{
    pdf::PageCache cache(800);
    QImage small(10, 10, QImage::Format_ARGB32);
    small.fill(Qt::white);
    QCOMPARE(small.sizeInBytes(), qint64(400));

    cache.insert(0, small, 1.0, 1.0, 1);
    cache.insert(1, small, 1.0, 1.0, 1);
    QCOMPARE(cache.count(), 2);
    QCOMPARE(cache.currentBytes(), qint64(800));
    QVERIFY(cache.contains(0));
    const pdf::PageCacheEntry *entry = cache.find(1);
    QVERIFY(entry != nullptr);
    QCOMPARE(entry->scale, 1.0);
    QCOMPARE(entry->token, 1);
    QCOMPARE(cache.pages(), QList<int>({0, 1}));

    QImage taller(10, 13, QImage::Format_ARGB32);
    taller.fill(Qt::black);
    QCOMPARE(taller.sizeInBytes(), qint64(520));
    cache.insert(0, taller, 2.0, 1.5, 4);
    QCOMPARE(cache.count(), 2);
    QCOMPARE(cache.currentBytes(), qint64(520 + 400));
    entry = cache.find(0);
    QVERIFY(entry != nullptr);
    QCOMPARE(entry->scale, 2.0);
    QCOMPARE(entry->dpr, 1.5);
    QCOMPARE(entry->token, 4);
    QCOMPARE(entry->image.height(), 13);

    cache.remove(0);
    QCOMPARE(cache.count(), 1);
    QCOMPARE(cache.currentBytes(), qint64(400));
    cache.remove(99);
    QCOMPARE(cache.count(), 1);
    cache.clear();
    QCOMPARE(cache.count(), 0);
    QCOMPARE(cache.currentBytes(), qint64(0));
    QVERIFY(cache.find(1) == nullptr);
}

void PreviewTests::pageCacheEvictionOrder()
{
    pdf::PageCache cache(800);
    QImage image(10, 10, QImage::Format_ARGB32);
    image.fill(Qt::white);
    for (int page = 0; page < 4; ++page)
        cache.insert(page, image, 1.0, 1.0, 1);
    QCOMPARE(cache.currentBytes(), qint64(1600));

    const auto distance = [](int page) {
        switch (page) {
        case 0:
            return 10.0;
        case 2:
            return 1.0;
        case 3:
            return 20.0;
        default:
            return 0.0;
        }
    };
    const QList<int> selected = cache.selectEvictions(800, QSet<int>({1}), distance, 1);
    QCOMPARE(setOf(selected), QSet<int>({0, 3}));
    QCOMPARE(selected.at(0), 3);

    const QList<int> all = cache.selectEvictions(400, QSet<int>({1}), distance, 1);
    QCOMPARE(setOf(all), QSet<int>({0, 2, 3}));
    QVERIFY(!all.contains(1));

    const int removed = cache.evictToLimit(QSet<int>({1}), distance, 1);
    QCOMPARE(removed, 2);
    QCOMPARE(cache.count(), 2);
    QCOMPARE(cache.currentBytes(), qint64(800));
    QVERIFY(cache.contains(1));
    QVERIFY(cache.contains(2));
    QVERIFY(!cache.contains(0));
    QVERIFY(!cache.contains(3));
}

void PreviewTests::pageCacheKeepsVisibleAndProtected()
{
    pdf::PageCache cache(800);
    QImage image(10, 10, QImage::Format_ARGB32);
    image.fill(Qt::white);
    for (int page = 0; page < 4; ++page)
        cache.insert(page, image, 1.0, 1.0, 1);

    const auto distance = [](int page) {
        switch (page) {
        case 0:
            return 10.0;
        case 2:
            return 1.0;
        case 3:
            return 20.0;
        default:
            return 0.0;
        }
    };
    const QSet<int> keepAll = {0, 1, 2, 3};
    const QList<int> evictions = cache.selectEvictions(0, keepAll, distance, 0);
    QCOMPARE(evictions.size(), 3);
    QVERIFY(!evictions.contains(0));
    QCOMPARE(evictions.at(0), 3);
    QCOMPARE(evictions.at(1), 2);
    QCOMPARE(evictions.at(2), 1);

    // Even when the cache is over the limit, the protected current page is kept
    // when the only alternatives are other visible pages.
    pdf::PageCache tiny(400);
    tiny.insert(0, image, 1.0, 1.0, 1);
    tiny.insert(1, image, 1.0, 1.0, 1);
    const int removed = tiny.evictToLimit(QSet<int>({0, 1}),
                                          [](int page) { return page == 1 ? 10.0 : 0.0; },
                                          0);
    QCOMPARE(removed, 1);
    QVERIFY(tiny.contains(0));
    QVERIFY(!tiny.contains(1));
    QCOMPARE(tiny.currentBytes(), qint64(400));

    pdf::PageCache single(400);
    single.insert(0, image, 1.0, 1.0, 1);
    QCOMPARE(single.evictToLimit(QSet<int>({0}),
                                 [](int) { return 0.0; }, 0),
             0);
    QVERIFY(single.contains(0));
}

void PreviewTests::helperIntegration()
{
    const QString helper = previewHelperCandidate();
    if (!QFileInfo::exists(helper))
        QSKIP("预览 helper 尚未构建/暂存（缺少 MMSTexPreview.exe）");
    const QDir helperDir(QFileInfo(helper).absolutePath());
    if (!QFileInfo::exists(helperDir.filePath(QStringLiteral("poppler-cpp.dll"))))
        QSKIP("预览 helper 的 Poppler 运行库尚未暂存到 helper 目录");
    if (QStandardPaths::findExecutable(QStringLiteral("xelatex")).isEmpty())
        QSKIP("未找到 xelatex，跳过预览 helper 集成测试");
    if (findSyncTexExecutable().isEmpty())
        QSKIP("未找到 synctex.exe，跳过预览 helper 集成测试");

    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString baseDir = temp.path();
    const QString sourcePath = QDir(baseDir).filePath(QStringLiteral("main.tex"));
    const QString buildDir = QDir(baseDir).filePath(QStringLiteral(".mmstex/build"));
    QVERIFY(QDir().mkpath(buildDir));
    const QString pdfPath = QDir(buildDir).filePath(QStringLiteral("main.pdf"));
    const QString synctexPath = QDir(buildDir).filePath(QStringLiteral("main.synctex.gz"));

    QFile source(sourcePath);
    QVERIFY(source.open(QIODevice::WriteOnly));
    source.write(QByteArrayLiteral(
        "\\documentclass{article}\n"
        "\\usepackage{xcolor}\n"
        "\\begin{document}\n"
        "Hello MMSTex preview.\n"
        "\\textcolor{red}{RED BLOCK}\n"
        "\n"
        "\\newpage\n"
        "Second page text.\n"
        "\\end{document}\n"));
    source.close();

    QProcess engine;
    engine.setWorkingDirectory(baseDir);
    engine.start(QStringLiteral("xelatex"),
                 QStringList{QStringLiteral("-synctex=1"),
                             QStringLiteral("-interaction=nonstopmode"),
                             QStringLiteral("-halt-on-error"),
                             QStringLiteral("-file-line-error"),
                             QStringLiteral("-output-directory=.mmstex/build"),
                             QStringLiteral("main.tex")});
    QVERIFY2(engine.waitForStarted(5000), "无法启动 xelatex");
    if (!engine.waitForFinished(120000)) {
        engine.kill();
        engine.waitForFinished(2000);
        QFAIL("xelatex 执行超时");
    }
    const QByteArray engineOutput = engine.readAllStandardOutput()
                                    + engine.readAllStandardError();
    if (engine.exitStatus() != QProcess::NormalExit || engine.exitCode() != 0) {
        QFAIL(qPrintable(QStringLiteral("xelatex 编译失败（退出码 %1）：\n%2")
                             .arg(engine.exitCode())
                             .arg(QString::fromUtf8(engineOutput))));
    }
    QVERIFY2(QFileInfo::exists(pdfPath), "xelatex 没有生成 PDF");
    QVERIFY2(QFileInfo::exists(synctexPath), "xelatex 没有生成 .synctex.gz");

    PreviewClient client;
    client.setHelperPath(helper);
    bool loaded = false;
    bool loadFailed = false;
    QString loadError;
    QVector<QSizeF> pageSizes;
    bool rendered = false;
    QImage renderedImage;
    QString renderError;
    QString renderFailure;
    connect(&client, &PreviewClient::pdfLoaded, this,
            [&](const QString &, int, const QVector<QSizeF> &sizes) {
                loaded = true;
                pageSizes = sizes;
            });
    connect(&client, &PreviewClient::pdfLoadFailed, this,
            [&](const QString &, int, const QString &error) {
                loadFailed = true;
                loadError = error;
            });
    connect(&client, &PreviewClient::pageRendered, this,
            [&](int, int page, const QImage &image) {
                if (page == 0) {
                    rendered = true;
                    renderedImage = image;
                }
            });
    connect(&client, &PreviewClient::pageRenderFailed, this,
            [&](int, int, const QString &error) {
                if (rendered)
                    renderFailure = error;
                else
                    renderError = error;
            });

    client.loadPdf(pdfPath);
    QTRY_VERIFY_WITH_TIMEOUT(loaded || loadFailed, 30000);
    if (loadFailed)
        QFAIL(qPrintable(QStringLiteral("预览 helper 加载 PDF 失败：%1").arg(loadError)));
    QVERIFY(loaded);
    QVERIFY(pageSizes.size() >= 2);
    QVERIFY(pageSizes.at(0).width() > 300.0);
    QVERIFY(pageSizes.at(0).height() > 300.0);
    QVERIFY(pageSizes.at(1).width() > 100.0);
    QVERIFY(pageSizes.at(1).height() > 100.0);

    QVERIFY(client.requestRender(0, 2.0) > 0);
    QTRY_VERIFY_WITH_TIMEOUT(rendered || !renderError.isEmpty(), 30000);
    if (!renderError.isEmpty())
        QFAIL(qPrintable(QStringLiteral("预览 helper 渲染失败：%1").arg(renderError)));
    QVERIFY(rendered);
    QVERIFY(!renderedImage.isNull());
    QCOMPARE(renderedImage.format(), QImage::Format_ARGB32);
    QVERIFY(renderedImage.width() > 300);
    QVERIFY(renderedImage.height() > 300);

    int redPixels = 0;
    int darkPixels = 0;
    for (int y = 0; y < renderedImage.height(); y += 2) {
        for (int x = 0; x < renderedImage.width(); x += 2) {
            const QColor color = renderedImage.pixelColor(x, y);
            if (color.red() > 150 && color.red() - color.green() > 60
                && color.red() - color.blue() > 60)
                ++redPixels;
            if (color.red() < 170 && color.green() < 170 && color.blue() < 170)
                ++darkPixels;
        }
    }
    QVERIFY2(redPixels > 20, "渲染结果中未检测到红色文字像素");
    QVERIFY2(darkPixels > 100, "渲染结果中未检测到深色文字像素");

    QCOMPARE(client.requestRender(999, 1.0), -1);
    QVERIFY(client.requestRender(0, 64.0) > 0);
    QTRY_VERIFY_WITH_TIMEOUT(!renderFailure.isEmpty(), 10000);
    QVERIFY(renderFailure.contains(QStringLiteral("过大")));

    ForwardRequest request;
    request.baseDir = baseDir;
    request.pdfFile = pdfPath;
    request.sourceFile = sourcePath;
    request.line = 5;
    const ForwardOutcome outcome = forwardSearch(request);
    QVERIFY2(outcome.valid, qPrintable(outcome.error));
    QCOMPARE(outcome.queriedLine, 5);
    QCOMPARE(outcome.hit.page, 1);
    QVERIFY(outcome.hit.isUsable());

    request.line = 6;
    const ForwardOutcome fallback = forwardSearch(request);
    QVERIFY2(fallback.valid, qPrintable(fallback.error));
    QVERIFY(fallback.queriedLine != 0);
    QVERIFY(qAbs(fallback.queriedLine - 6) <= 30);
    QVERIFY(fallback.hit.isUsable());
    QVERIFY(fallback.hit.page >= 1);

    QString reverseError;
    const EditResult reverse = reverseSearch(QString(), baseDir, pdfPath,
                                             outcome.hit.page, outcome.hit.x,
                                             outcome.hit.y, &reverseError, 8000);
    QVERIFY2(reverse.valid, qPrintable(reverseError));
    QCOMPARE(reverse.line, outcome.queriedLine);
    QVERIFY2(sameFile(reverse.input, sourcePath),
             qPrintable(QStringLiteral("反向搜索结果文件不匹配：%1").arg(reverse.input)));

    bool missingFailed = false;
    QString missingError;
    loaded = false;
    loadFailed = false;
    connect(&client, &PreviewClient::pdfLoadFailed, this,
            [&](const QString &, int, const QString &error) {
                missingFailed = true;
                missingError = error;
            });
    client.loadPdf(QDir(baseDir).filePath(QStringLiteral("missing.pdf")));
    QTRY_VERIFY_WITH_TIMEOUT(missingFailed || loaded, 10000);
    QVERIFY2(missingFailed, "加载不存在的 PDF 应当失败");
    QVERIFY(!missingError.isEmpty());
    client.shutdown();
}

void PreviewTests::multiFileSyncTexIntegration()
{
    if (QStandardPaths::findExecutable(QStringLiteral("xelatex")).isEmpty())
        QSKIP("未找到 xelatex，跳过多文件 SyncTeX 集成测试");
    if (findSyncTexExecutable().isEmpty())
        QSKIP("未找到 synctex.exe，跳过多文件 SyncTeX 集成测试");

    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString baseDir = temp.path();
    const QString outputDir = QDir(baseDir).filePath(QStringLiteral(".mmstex/build"));
    QVERIFY(QDir().mkpath(QDir(outputDir).filePath(QStringLiteral("chapters"))));
    QVERIFY(QDir().mkpath(QDir(baseDir).filePath(QStringLiteral("chapters"))));
    const QString mainPath = QDir(baseDir).filePath(QStringLiteral("main.tex"));
    const QString ch1Path = QDir(baseDir).filePath(QStringLiteral("chapters/ch1.tex"));
    const QString ch2Path = QDir(baseDir).filePath(QStringLiteral("chapters/ch2.tex"));
    const QString pdfPath = QDir(outputDir).filePath(QStringLiteral("main.pdf"));

    const auto writeText = [](const QString &path, const QByteArray &data) {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    };
    QVERIFY(writeText(mainPath, QByteArrayLiteral(
        "\\documentclass{article}\n"
        "\\begin{document}\n"
        "\\include{chapters/ch1}\n"
        "\\include{chapters/ch2}\n"
        "\\end{document}\n")));
    QVERIFY(writeText(ch1Path, QByteArrayLiteral(
        "Chapter one first line.\n"
        "\n"
        "Chapter one unique text.\n")));
    QVERIFY(writeText(ch2Path, QByteArrayLiteral("Chapter two unique text.\n")));

    QProcess engine;
    engine.setWorkingDirectory(baseDir);
    engine.start(QStringLiteral("xelatex"),
                 QStringList{QStringLiteral("-synctex=1"),
                             QStringLiteral("-interaction=nonstopmode"),
                             QStringLiteral("-halt-on-error"),
                             QStringLiteral("-file-line-error"),
                             QStringLiteral("-output-directory=.mmstex/build"),
                             QStringLiteral("main.tex")});
    QVERIFY2(engine.waitForStarted(5000), "无法启动 xelatex");
    if (!engine.waitForFinished(120000)) {
        engine.kill();
        engine.waitForFinished(2000);
        QFAIL("xelatex 执行超时");
    }
    const QByteArray output = engine.readAllStandardOutput() + engine.readAllStandardError();
    if (engine.exitStatus() != QProcess::NormalExit || engine.exitCode() != 0) {
        QFAIL(qPrintable(QStringLiteral("多文件 xelatex 编译失败（退出码 %1）：\n%2")
                             .arg(engine.exitCode())
                             .arg(QString::fromUtf8(output))));
    }
    QVERIFY2(QFileInfo::exists(pdfPath), "xelatex 没有生成多文件 PDF");
    QVERIFY2(QFileInfo::exists(QDir(outputDir).filePath(QStringLiteral("main.synctex.gz"))),
             "xelatex 没有生成多文件 .synctex.gz");

    ForwardRequest request;
    request.baseDir = baseDir;
    request.pdfFile = pdfPath;
    request.sourceFile = ch1Path;
    request.line = 3;
    const ForwardOutcome ch1Forward = forwardSearch(request);
    QVERIFY2(ch1Forward.valid, qPrintable(ch1Forward.error));
    QCOMPARE(ch1Forward.queriedLine, 3);
    QCOMPARE(ch1Forward.hit.page, 1);
    QVERIFY(ch1Forward.hit.isUsable());

    QString ch1Error;
    const EditResult ch1Reverse = reverseSearch(
        QString(), baseDir, pdfPath, ch1Forward.hit.page, ch1Forward.hit.x,
        ch1Forward.hit.y, &ch1Error, 8000);
    QVERIFY2(ch1Reverse.valid, qPrintable(ch1Error));
    QVERIFY2(sameFile(ch1Reverse.input, ch1Path),
             qPrintable(QStringLiteral("反向搜索未定位到章节文件：%1").arg(ch1Reverse.input)));
    QCOMPARE(ch1Reverse.line, 3);

    request.sourceFile = ch2Path;
    request.line = 1;
    const ForwardOutcome ch2Forward = forwardSearch(request);
    QVERIFY2(ch2Forward.valid, qPrintable(ch2Forward.error));
    QCOMPARE(ch2Forward.queriedLine, 1);
    QVERIFY(ch2Forward.hit.page >= 2);
    QVERIFY(ch2Forward.hit.isUsable());

    QString ch2Error;
    const EditResult ch2Reverse = reverseSearch(
        QString(), baseDir, pdfPath, ch2Forward.hit.page, ch2Forward.hit.x,
        ch2Forward.hit.y, &ch2Error, 8000);
    QVERIFY2(ch2Reverse.valid, qPrintable(ch2Error));
    QVERIFY2(sameFile(ch2Reverse.input, ch2Path),
             qPrintable(QStringLiteral("反向搜索未定位到第二个章节文件：%1").arg(ch2Reverse.input)));
    QCOMPARE(ch2Reverse.line, 1);
}

QTEST_GUILESS_MAIN(PreviewTests)

#include "PreviewTests.moc"
