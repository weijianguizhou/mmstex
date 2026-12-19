#pragma once

#include <QString>
#include <QVector>

#include <functional>

namespace mmstex::synctex {

struct ViewBox {
    int page = 0;
    double x = 0.0;
    double y = 0.0;
    double h = 0.0;
    double v = 0.0;
    double width = 0.0;
    double height = 0.0;

    bool isUsable() const;
    bool sameGeometryAs(const ViewBox &other) const;
    QString geometryKey() const;
};

struct EditResult {
    bool valid = false;
    QString input;
    int line = 0;
    int column = -1;
};

QVector<ViewBox> parseViewOutput(const QString &output);
QVector<EditResult> parseEditOutputs(const QString &output,
                                     const QString &baseDir = QString());
// Returns the last valid record when a point maps to several source lines
// (for example nested commands on the same visual line).
EditResult parseEditOutput(const QString &output, const QString &baseDir = QString());

QString findSyncTexExecutable();
QString normalizeInputPath(const QString &input, const QString &baseDir);

struct ForwardOutcome {
    bool valid = false;
    int queriedLine = -1; // line that produced the hit (may be a fallback line)
    ViewBox hit;
    QString error;
};

// Pure fallback resolver used by forwardSearch and unit tests. For each line it
// asks queryLine() for SyncTeX boxes, then verifies a box actually maps to that
// line via actualLinesFor() (all source lines returned by synctex edit at the
// box point). If the requested line is unmapped, scans upward first and then
// downward up to maxFallbackLines lines.
ForwardOutcome resolveForwardLine(
    int requestedLine,
    const std::function<QVector<ViewBox>(int)> &queryLine,
    const std::function<QVector<int>(const ViewBox &)> &actualLinesFor,
    int maxFallbackLines = 30);

struct ForwardRequest {
    QString program;   // synctex executable; empty -> findSyncTexExecutable()
    QString baseDir;   // project root directory (working directory for the CLI)
    QString pdfFile;   // absolute PDF path
    QString sourceFile; // absolute source path
    int line = 1;
};

ForwardOutcome forwardSearch(const ForwardRequest &request, int maxFallbackLines = 30);

EditResult reverseSearch(const QString &program, const QString &baseDir,
                         const QString &pdfFile, int page, double x, double y,
                         QString *error = nullptr, int timeoutMs = 5000);

} // namespace mmstex::synctex
