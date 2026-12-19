#pragma once

#include "build/LogParser.h"

#include <QByteArray>
#include <QElapsedTimer>
#include <QMetaType>
#include <QObject>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QVector>

class QProcess;

namespace mmstex {

struct BuildRequest {
    QString rootFile;
    QString engine = QStringLiteral("xelatex");
    int maxPasses = 5;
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
    int passes = 0;
    QString rootFile;
};

// Runs the TeX engine and optional bibliography/index helpers as child
// processes. Multi-pass builds rerun while LaTeX asks for another pass. On
// Windows every active child is assigned to a Job Object so cancelling
// terminates the complete process tree. The editor process never loads the
// TeX engine or PDF renderer in-process.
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
    enum class Phase {
        Idle,
        EnginePass,
        Bibtex,
        Biber,
        Makeindex
    };

    void startEnginePass();
    void advanceAfterEnginePass();
    void advanceAfterAuxTool();
    void startBibtex();
    void startBiber();
    void startMakeindex();
    void launchProcess(const QString &program,
                       const QStringList &arguments,
                       const QString &workingDirectory,
                       const QProcessEnvironment &environment);
    void finishSuccessfulChain();
    void finishBuild(bool success, int exitCode, const QString &errorMessage);
    void appendNotice(const QString &text);
    void appendCaptured(const QByteArray &bytes);
    void flushPendingOutput();
    QString engineLogText() const;
    bool engineLogNeedsRerun(const QString &logText) const;
    bool auxRequestsBibtex() const;
    QString phaseName() const;

    void onProcessStarted();
    void readAvailableOutput();
    void onProcessFinished(int exitCode, int exitStatus);
    void onProcessError(int error);
    void createJob();
    void cleanupJob();
    void terminateCurrentProcessTree();

    QProcess *m_process = nullptr;
    void *m_jobHandle = nullptr;
    bool m_processInJob = false;
    bool m_running = false;
    bool m_cancelRequested = false;
    bool m_captureTruncated = false;
    QByteArray m_output;
    QByteArray m_pendingOutput;
    QElapsedTimer m_timer;
    QString m_rootFile;
    QString m_baseDirectory;
    QString m_outputDirectory;
    QString m_outputStem;
    QString m_pdfFile;
    QString m_engineProgram;
    QStringList m_engineArguments;
    QProcessEnvironment m_engineEnvironment;
    QString m_lastError;
    Phase m_phase = Phase::Idle;
    int m_pass = 0;
    int m_maxPasses = 5;
    bool m_bibDone = false;
    bool m_indexDone = false;
    bool m_forceRerun = false;
    bool m_lastEngineOk = false;
    int m_lastEngineExit = -1;
};

} // namespace mmstex

Q_DECLARE_METATYPE(mmstex::BuildResult)
