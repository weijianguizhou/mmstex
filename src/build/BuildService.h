#pragma once

#include "build/LogParser.h"

#include <QByteArray>
#include <QElapsedTimer>
#include <QMetaType>
#include <QObject>
#include <QString>
#include <QVector>

class QProcess;

namespace mmstex {

struct BuildRequest {
    QString rootFile;
    QString engine = QStringLiteral("xelatex");
};

struct BuildResult {
    bool success = false;
    bool canceled = false;
    int exitCode = -1;
    qint64 elapsedMs = 0;
    QString log;
    QVector<Issue> issues;
    QString pdfFile;
    QString errorMessage;
};

// Runs one TeX engine at a time in a child process. On Windows the engine is
// assigned to a Job Object so cancelling terminates the complete process tree.
// The editor process never loads the TeX engine or PDF renderer in-process.
class BuildService final : public QObject {
    Q_OBJECT

public:
    explicit BuildService(QObject *parent = nullptr);
    ~BuildService() override;

    bool isRunning() const;
    bool start(const BuildRequest &request);
    void cancel();
    QString lastError() const;

signals:
    void outputReady(const QString &text);
    void finished(const mmstex::BuildResult &result);

private:
    void onProcessStarted();
    void readAvailableOutput();
    void onProcessFinished(int exitCode, int exitStatus);
    void onProcessError(int error);
    void cleanupJob();

    QProcess *m_process = nullptr;
    void *m_jobHandle = nullptr;
    bool m_processInJob = false;
    bool m_running = false;
    bool m_cancelRequested = false;
    bool m_captureTruncated = false;
    QByteArray m_output;
    QElapsedTimer m_timer;
    QString m_rootFile;
    QString m_baseDirectory;
    QString m_pdfFile;
    QString m_lastError;
};

} // namespace mmstex

Q_DECLARE_METATYPE(mmstex::BuildResult)

