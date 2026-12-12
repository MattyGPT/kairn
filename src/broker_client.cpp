#include "broker_client.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QTextStream>

namespace kairn {

namespace {

constexpr auto kPkexecBin = "/usr/bin/pkexec";

void sendOmarchyPolkitHint(const QString &commandLine, const QString &reason) {
    if (reason.isEmpty())
        return;
    const QString omarchyShell = QStandardPaths::findExecutable(QStringLiteral("omarchy-shell"));
    if (omarchyShell.isEmpty())
        return;

    QProcess hintProc;
    hintProc.setProgram(omarchyShell);
    hintProc.setArguments({
        QStringLiteral("-q"),
        QStringLiteral("omarchy.polkit"),
        QStringLiteral("expect"),
        commandLine,
        reason,
    });
    hintProc.start(QIODevice::ReadOnly);
    if (hintProc.waitForStarted(1000)) {
        hintProc.waitForFinished(1500);
    }
}

} // namespace

ProcessBrokerClient::ProcessBrokerClient(QObject *parent, const QString &helperBinaryOverride)
    : IBrokerClient(parent), m_helperBinaryOverride(helperBinaryOverride) {
    m_inactivityTimer.setSingleShot(true);
    m_inactivityTimer.setInterval(15 * 60 * 1000);
    connect(&m_inactivityTimer, &QTimer::timeout, this, &ProcessBrokerClient::onInactivityTimeout);
}

ProcessBrokerClient::~ProcessBrokerClient() { disconnectBroker(); }

QString ProcessBrokerClient::resolveHelperBinary(bool systemMode, const QString &overridePath) {
    if (!overridePath.isEmpty() && QFileInfo::exists(overridePath))
        return overridePath;

    const QString envOverride = qEnvironmentVariable("KAIRN_HELPER_PATH");
    if (!envOverride.isEmpty() && QFileInfo::exists(envOverride))
        return envOverride;

    const QString systemInstalled = QStringLiteral("/usr/lib/kairn/kairn-helper");
    const QString sibling = QCoreApplication::applicationDirPath() + QStringLiteral("/kairn-helper");
    const QString localInstalled = QDir::homePath() + QStringLiteral("/.local/lib/kairn/kairn-helper");

    if (systemMode) {
        if (QFileInfo::exists(systemInstalled))
            return systemInstalled;
        if (QFileInfo::exists(sibling))
            return sibling;
        if (QFileInfo::exists(localInstalled))
            return localInstalled;
        return systemInstalled;
    }

    if (QFileInfo::exists(sibling))
        return sibling;
    if (QFileInfo::exists(systemInstalled))
        return systemInstalled;
    if (QFileInfo::exists(localInstalled))
        return localInstalled;
    return sibling;
}

void ProcessBrokerClient::connectUser(const QString &configPath) {
    startHelper(BrokerMode::User, configPath, {});
}

void ProcessBrokerClient::connectSystem(const QString &configPath, const QString &polkitReason) {
    startHelper(BrokerMode::System, configPath, polkitReason);
}

void ProcessBrokerClient::disconnectBroker() {
    m_inactivityTimer.stop();
    m_stdoutBuffer.clear();

    if (m_process) {
        QProcess *proc = m_process;
        m_process = nullptr;
        proc->disconnect(this);

        if (proc->state() != QProcess::NotRunning) {
            proc->closeWriteChannel();
            if (!proc->waitForFinished(1500)) {
                proc->terminate();
                if (!proc->waitForFinished(1500)) {
                    proc->kill();
                    proc->waitForFinished(1000);
                }
            }
        }
        proc->deleteLater();
    }

    failAllPending(rpc::kErrCancelled, QStringLiteral("Broker disconnected."));
    setUnlockingState(false);
    setConnectedState(false);
    setModeState(BrokerMode::Disconnected);
}

qint64 ProcessBrokerClient::call(const QString &method, const QJsonObject &params, Callback callback) {
    const qint64 id = m_nextId++;
    if (!m_process || m_process->state() != QProcess::Running || !m_connected) {
        if (callback) {
            callback(RpcResponse::failure(id, rpc::kErrUnauthorized, QStringLiteral("Broker not connected.")));
        }
        return id;
    }

    RpcRequest req;
    req.id = id;
    req.method = method;
    req.params = params;

    if (callback)
        m_pending.insert(id, std::move(callback));

    const QByteArray wire = req.toLine();
    if (m_process->write(wire) != wire.size()) {
        auto cb = m_pending.take(id);
        if (cb)
            cb(RpcResponse::failure(id, rpc::kErrInternal, QStringLiteral("Failed to write JSON-RPC request to helper.")));
        return id;
    }

    resetInactivityTimer();
    return id;
}

void ProcessBrokerClient::setInactivityTimeoutMs(int ms) {
    if (ms > 0) {
        m_inactivityTimer.setInterval(ms);
        resetInactivityTimer();
    } else {
        m_inactivityTimer.stop();
    }
}

void ProcessBrokerClient::setJobActive(bool active) {
    m_jobActive = active;
    if (m_jobActive)
        m_inactivityTimer.stop();
    else
        resetInactivityTimer();
}

void ProcessBrokerClient::startHelper(BrokerMode targetMode, const QString &configPath, const QString &polkitReason) {
    disconnectBroker();

    if (!configPath.isEmpty() && !validate::isValidConfigPath(configPath)) {
        emit brokerError(QStringLiteral("Invalid repository configuration path."));
        return;
    }

    const bool isSystem = (targetMode == BrokerMode::System);
    const QString helperPath = resolveHelperBinary(isSystem, m_helperBinaryOverride);
    if (!QFileInfo::exists(helperPath)) {
        emit brokerError(QStringLiteral("Helper binary not found: ") + helperPath);
        return;
    }

    QStringList helperArgs;
    helperArgs.append(isSystem ? QStringLiteral("--mode=system") : QStringLiteral("--mode=user"));
    if (!configPath.isEmpty())
        helperArgs.append(QStringLiteral("--config=") + configPath);

    m_configPath = configPath;
    setModeState(targetMode);
    setUnlockingState(true);

    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::SeparateChannels);
    connect(m_process, &QProcess::readyReadStandardOutput, this, &ProcessBrokerClient::onReadyReadStdout);
    connect(m_process, &QProcess::readyReadStandardError, this, &ProcessBrokerClient::onReadyReadStderr);
    connect(m_process, &QProcess::finished, this, &ProcessBrokerClient::onProcessFinished);
    connect(m_process, &QProcess::errorOccurred, this, &ProcessBrokerClient::onProcessError);

    if (isSystem) {
        const QString reason = polkitReason.isEmpty()
                                   ? QStringLiteral("Unlock system Kopia backup repository in Kairn")
                                   : polkitReason;
        const QString expectedCmd = helperPath + ' ' + helperArgs.join(' ');
        sendOmarchyPolkitHint(expectedCmd, reason);

        QStringList pkexecArgs;
        pkexecArgs.append(helperPath);
        pkexecArgs.append(helperArgs);
        m_process->setProgram(QString::fromLatin1(kPkexecBin));
        m_process->setArguments(pkexecArgs);
    } else {
        m_process->setProgram(helperPath);
        m_process->setArguments(helperArgs);
    }

    m_process->start(QIODevice::ReadWrite);
    if (!m_process->waitForStarted(5000)) {
        const QString err = m_process ? m_process->errorString() : QStringLiteral("Process failed to start.");
        disconnectBroker();
        emit brokerError(QStringLiteral("Failed to launch kairn-helper: ") + err);
        return;
    }

    // Send initial handshake ping; once the helper replies, mark session connected/unlocked.
    const qint64 pingId = m_nextId++;
    RpcRequest pingReq;
    pingReq.id = pingId;
    pingReq.method = QString::fromLatin1(rpc::methods::kPing);
    pingReq.params = QJsonObject{};

    m_pending.insert(pingId, [this](const RpcResponse &resp) {
        if (!m_process)
            return;
        if (resp.ok) {
            setUnlockingState(false);
            setConnectedState(true);
            resetInactivityTimer();
        } else {
            const QString msg = resp.error.message.isEmpty() ? QStringLiteral("Helper handshake failed.")
                                                             : resp.error.message;
            disconnectBroker();
            emit brokerError(msg);
        }
    });

    const QByteArray wire = pingReq.toLine();
    m_process->write(wire);
}

void ProcessBrokerClient::onReadyReadStdout() {
    if (!m_process)
        return;
    m_stdoutBuffer.append(m_process->readAllStandardOutput());
    for (;;) {
        const qsizetype nl = m_stdoutBuffer.indexOf('\n');
        if (nl < 0)
            break;
        const QByteArray line = m_stdoutBuffer.left(nl).trimmed();
        m_stdoutBuffer.remove(0, nl + 1);
        if (!line.isEmpty())
            handleIncomingLine(line);
    }
}

void ProcessBrokerClient::onReadyReadStderr() {
    if (!m_process)
        return;
    const QByteArray errChunk = m_process->readAllStandardError();
    if (!errChunk.isEmpty()) {
        const QString text = QString::fromUtf8(errChunk).trimmed();
        if (!text.isEmpty()) {
            RpcNotification logNotif;
            logNotif.method = QString::fromLatin1(rpc::notifications::kHelperLog);
            logNotif.params = QJsonObject{{"line", text}, {"message", text}};
            emit notificationReceived(logNotif);
        }
    }
}

void ProcessBrokerClient::onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus) {
    QProcess *finishedProc = m_process;
    if (!finishedProc)
        return;

    // Drain any final stdout bytes before cleaning up.
    onReadyReadStdout();

    const QString stderrTail = QString::fromUtf8(finishedProc->readAllStandardError()).trimmed();
    m_process = nullptr;
    finishedProc->disconnect(this);
    finishedProc->deleteLater();
    m_inactivityTimer.stop();
    m_stdoutBuffer.clear();

    const bool wasSystem = (m_mode == BrokerMode::System);
    const bool wasUnlocking = m_unlocking || !m_connected;

    QString message;
    if (wasSystem && wasUnlocking && (exitCode == 126 || exitCode == 127)) {
        message = QStringLiteral("Authentication canceled.");
    } else if (exitStatus == QProcess::CrashExit) {
        message = QStringLiteral("Helper process terminated unexpectedly.");
    } else if (exitCode != 0) {
        message = stderrTail.isEmpty()
                      ? QStringLiteral("Helper exited with status %1.").arg(exitCode)
                      : stderrTail;
    }

    failAllPending(wasSystem && wasUnlocking && (exitCode == 126 || exitCode == 127)
                       ? rpc::kErrUnauthorized
                       : rpc::kErrCancelled,
                   message.isEmpty() ? QStringLiteral("Helper process closed.") : message);

    setUnlockingState(false);
    setConnectedState(false);
    setModeState(BrokerMode::Disconnected);

    if (!message.isEmpty())
        emit brokerError(message);
}

void ProcessBrokerClient::onProcessError(QProcess::ProcessError error) {
    if (!m_process)
        return;
    // Ignore normal pipe closure errors when disconnecting.
    if (error == QProcess::WriteError && !m_connected && !m_unlocking)
        return;

    const QString errStr = m_process->errorString();
    if (error == QProcess::FailedToStart) {
        const QString msg = (m_mode == BrokerMode::System)
                                ? QStringLiteral("Unable to start polkit authentication (pkexec): ") + errStr
                                : QStringLiteral("Unable to start kairn-helper: ") + errStr;
        disconnectBroker();
        emit brokerError(msg);
    }
}

void ProcessBrokerClient::onInactivityTimeout() {
    if (m_mode == BrokerMode::System && m_connected && !m_jobActive) {
        disconnectBroker();
        emit autoLocked();
    }
}

void ProcessBrokerClient::handleIncomingLine(const QByteArray &line) {
    RpcResponse resp;
    if (RpcResponse::parseLine(line, &resp)) {
        resetInactivityTimer();
        auto it = m_pending.find(resp.id);
        if (it != m_pending.end()) {
            Callback cb = std::move(it.value());
            m_pending.erase(it);
            if (cb)
                cb(resp);
        }
        return;
    }

    RpcNotification notif;
    if (RpcNotification::parseLine(line, &notif)) {
        resetInactivityTimer();
        emit notificationReceived(notif);
        return;
    }

    QTextStream(stderr) << "[ProcessBrokerClient] Ignoring unparseable helper line\n";
}

void ProcessBrokerClient::failAllPending(int code, const QString &message) {
    const auto callbacks = m_pending;
    m_pending.clear();
    for (auto it = callbacks.begin(); it != callbacks.end(); ++it) {
        if (it.value())
            it.value()(RpcResponse::failure(it.key(), code, message));
    }
}

void ProcessBrokerClient::resetInactivityTimer() {
    if (m_mode == BrokerMode::System && m_connected && !m_jobActive && m_inactivityTimer.interval() > 0)
        m_inactivityTimer.start();
}

void ProcessBrokerClient::setConnectedState(bool connected) {
    if (m_connected != connected) {
        m_connected = connected;
        emit connectedChanged(m_connected);
    }
}

void ProcessBrokerClient::setUnlockingState(bool unlocking) {
    if (m_unlocking != unlocking) {
        m_unlocking = unlocking;
        emit unlockingChanged(m_unlocking);
    }
}

void ProcessBrokerClient::setModeState(BrokerMode mode) {
    if (m_mode != mode) {
        m_mode = mode;
        emit modeChanged(m_mode);
    }
}

} // namespace kairn
