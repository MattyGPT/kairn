#include "broker_client.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

namespace kairn {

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
    if (QFileInfo::exists(localInstalled))
        return localInstalled;
    if (QFileInfo::exists(systemInstalled))
        return systemInstalled;
    return sibling;
}

void ProcessBrokerClient::connectUser(const QString &configPath) { startHelper(BrokerMode::User, configPath, {}); }

void ProcessBrokerClient::connectSystem(const QString &configPath, const QString &polkitReason) {
    startHelper(BrokerMode::System, configPath, polkitReason);
}

void ProcessBrokerClient::disconnectBroker() {
    m_inactivityTimer.stop();
    if (m_process) {
        m_process->disconnect(this);
        if (m_process->state() != QProcess::NotRunning) {
            m_process->closeWriteChannel();
            if (!m_process->waitForFinished(1000)) {
                m_process->terminate();
                if (!m_process->waitForFinished(1000))
                    m_process->kill();
            }
        }
        m_process->deleteLater();
        m_process = nullptr;
    }
    failAllPending(rpc::kErrCancelled, QStringLiteral("Broker disconnected."));
    setUnlockingState(false);
    setConnectedState(false);
    setModeState(BrokerMode::Disconnected);
}

qint64 ProcessBrokerClient::call(const QString &, const QJsonObject &, Callback callback) {
    const qint64 id = m_nextId++;
    if (callback) {
        callback(RpcResponse::failure(id, rpc::kErrUnauthorized, QStringLiteral("Broker not connected.")));
    }
    return id;
}

void ProcessBrokerClient::setInactivityTimeoutMs(int ms) {
    if (ms > 0)
        m_inactivityTimer.setInterval(ms);
    else
        m_inactivityTimer.stop();
}

void ProcessBrokerClient::setJobActive(bool active) {
    m_jobActive = active;
    if (m_jobActive)
        m_inactivityTimer.stop();
    else
        resetInactivityTimer();
}

void ProcessBrokerClient::startHelper(BrokerMode targetMode, const QString &configPath, const QString &) {
    disconnectBroker();
    m_configPath = configPath;
    setModeState(targetMode);
    emit brokerError(QStringLiteral("ProcessBrokerClient stub: implemented in Stage 2B."));
}

void ProcessBrokerClient::onReadyReadStdout() {}
void ProcessBrokerClient::onReadyReadStderr() {}
void ProcessBrokerClient::onProcessFinished(int, QProcess::ExitStatus) {}
void ProcessBrokerClient::onProcessError(QProcess::ProcessError) {}

void ProcessBrokerClient::onInactivityTimeout() {
    if (m_mode == BrokerMode::System && m_connected && !m_jobActive) {
        disconnectBroker();
        emit autoLocked();
    }
}

void ProcessBrokerClient::handleIncomingLine(const QByteArray &) {}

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
