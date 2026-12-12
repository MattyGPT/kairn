#pragma once

// Core-only JSON-RPC 2.0 server for kairn-helper (zero QtGui/Qml dependencies).
// Runs over newline-delimited stdin/stdout pipes in user or system mode.

#include "core/rpc_protocol.h"
#include "core/types.h"

#include <QByteArray>
#include <QHash>
#include <QMutex>
#include <QObject>
#include <QProcess>
#include <QSocketNotifier>
#include <QString>
#include <QStringList>
#include <functional>

namespace kairn {

class HelperServer : public QObject {
    Q_OBJECT

public:
    enum class Mode {
        User,
        System,
    };

    explicit HelperServer(Mode mode, const QString &configPath, QObject *parent = nullptr);
    ~HelperServer() override;

    Mode mode() const { return m_mode; }
    QString configPath() const { return m_configPath; }

    // Processes a single JSON-RPC request synchronously (running a nested event loop
    // if the method executes asynchronously) and returns its response.
    RpcResponse handleRequest(const RpcRequest &request);

    // Starts reading newline-delimited JSON-RPC requests from stdin and writing
    // responses/notifications to stdout until stdin EOF, SIGTERM/SIGINT, or helper.shutdown.
    int runEventLoop();

    // Triggers immediate clean shutdown: cancels active jobs, unmounts FUSE mounts,
    // releases mutation lockfile, and emits shutdownRequested().
    void requestGracefulShutdown();

signals:
    void shutdownRequested();

private slots:
    void onStdinActivated();

private:
    using Responder = std::function<void(const RpcResponse &)>;

    struct CommandResult {
        bool started = false;
        bool timedOut = false;
        int exitCode = -1;
        QProcess::ExitStatus exitStatus = QProcess::CrashExit;
        QByteArray stdOut;
        QByteArray stdErr;
        QString errorString;
    };

    struct ActiveJob {
        QString jobId;
        qint64 requestId = 0;
        QString kind;
        QProcess *process = nullptr;
        bool holdsMutationLock = false;
        bool cancelled = false;
        QDateTime startedAt;
        QByteArray stdOut;
        QByteArray stdErr;
        QByteArray lineBuf;
    };

    struct ActiveMount {
        QString objectId;
        QString mountPoint;
        QProcess *process = nullptr;
    };

    void processIncomingLine(const QByteArray &line);
    void dispatchRequest(const RpcRequest &request, Responder respond);

    void sendResponse(const RpcResponse &response);
    void sendNotification(const QString &method, const QJsonObject &params);
    void writeStdoutLine(const QByteArray &line);

    QString resolveConfigPath(const QJsonObject &params, QString *error) const;
    QStringList baseKopiaArgs(const QString &cfgPath) const;

    bool acquireMutationLock(const QString &cfgPath, QString *error);
    void releaseMutationLock();

    CommandResult runCommandSync(const QString &binaryPath, const QStringList &args,
                                 int timeoutMs = 120000) const;

    void cleanupActiveJobs();
    void cleanupActiveMounts();
    bool unmountPath(const QString &mountPoint, bool lazyFallback);

    // Method handlers (read-only)
    RpcResponse handlePing(const RpcRequest &req);
    RpcResponse handleRepoStatus(const RpcRequest &req);
    RpcResponse handleSnapshotList(const RpcRequest &req);
    RpcResponse handleSnapshotLs(const RpcRequest &req);
    void handleSnapshotVersions(const RpcRequest &req, Responder respond);
    void handleSnapshotEstimate(const RpcRequest &req, Responder respond);
    RpcResponse handleSnapshotDiff(const RpcRequest &req);
    void handleSnapshotPreview(const RpcRequest &req, Responder respond);
    RpcResponse handleContentStats(const RpcRequest &req);
    RpcResponse handleBlobStats(const RpcRequest &req);
    RpcResponse handleMaintenanceInfo(const RpcRequest &req);
    RpcResponse handlePolicyShow(const RpcRequest &req);
    RpcResponse handlePolicyList(const RpcRequest &req);
    RpcResponse handleFailureLog(const RpcRequest &req);

    // Method handlers (mutating / actions)
    void handleBackupStart(const RpcRequest &req, Responder respond);
    RpcResponse handleBackupCancel(const RpcRequest &req);
    void handleRestoreRun(const RpcRequest &req, Responder respond);
    RpcResponse handleMountStart(const RpcRequest &req);
    RpcResponse handleMountStop(const RpcRequest &req);
    RpcResponse handlePolicySet(const RpcRequest &req);
    RpcResponse handleSnapshotPin(const RpcRequest &req);
    RpcResponse handleSnapshotDelete(const RpcRequest &req);
    void handleMaintenanceRun(const RpcRequest &req, Responder respond);
    void handleSnapshotVerify(const RpcRequest &req, Responder respond);
    RpcResponse handleSourcesApply(const RpcRequest &req);
    RpcResponse handleScheduleApply(const RpcRequest &req);
    RpcResponse handleScheduleSetPaused(const RpcRequest &req);

    Mode m_mode = Mode::User;
    QString m_configPath;
    QSocketNotifier *m_stdinNotifier = nullptr;
    QByteArray m_stdinBuffer;
    bool m_shuttingDown = false;
    bool m_eventLoopMode = false;

    QMutex m_mutationMutex;
    bool m_mutationActive = false;
    int m_lockFd = -1;

    QHash<QString, ActiveJob *> m_activeJobs;
    QHash<QString, ActiveMount> m_activeMounts;
};

} // namespace kairn
