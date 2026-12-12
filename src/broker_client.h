#pragma once

// Frozen IPC broker client interface between kairn GUI and kairn-helper.
// UI and tests program against IBrokerClient; ProcessBrokerClient spawns
// kairn-helper directly (user mode) or via pkexec (system mode).

#include "core/rpc_protocol.h"

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QTimer>
#include <functional>

namespace kairn {

enum class BrokerMode {
    Disconnected,
    User,
    System,
};

class IBrokerClient : public QObject {
    Q_OBJECT

public:
    using Callback = std::function<void(const RpcResponse &)>;

    explicit IBrokerClient(QObject *parent = nullptr) : QObject(parent) {}
    ~IBrokerClient() override = default;

    virtual BrokerMode mode() const = 0;
    virtual bool isConnected() const = 0;
    virtual bool isUnlocking() const = 0;
    virtual QString configPath() const = 0;

    virtual void connectUser(const QString &configPath) = 0;
    virtual void connectSystem(const QString &configPath, const QString &polkitReason = {}) = 0;
    virtual void disconnectBroker() = 0;

    virtual qint64 call(const QString &method, const QJsonObject &params, Callback callback) = 0;

    virtual void setInactivityTimeoutMs(int ms) = 0;
    virtual void setJobActive(bool active) = 0;

signals:
    void connectedChanged(bool connected);
    void unlockingChanged(bool unlocking);
    void modeChanged(kairn::BrokerMode mode);
    void notificationReceived(const kairn::RpcNotification &notification);
    void brokerError(const QString &message);
    void autoLocked();
};

class ProcessBrokerClient : public IBrokerClient {
    Q_OBJECT

public:
    explicit ProcessBrokerClient(QObject *parent = nullptr, const QString &helperBinaryOverride = {});
    ~ProcessBrokerClient() override;

    BrokerMode mode() const override { return m_mode; }
    bool isConnected() const override { return m_connected; }
    bool isUnlocking() const override { return m_unlocking; }
    QString configPath() const override { return m_configPath; }

    void connectUser(const QString &configPath) override;
    void connectSystem(const QString &configPath, const QString &polkitReason = {}) override;
    void disconnectBroker() override;

    qint64 call(const QString &method, const QJsonObject &params, Callback callback) override;

    void setInactivityTimeoutMs(int ms) override;
    void setJobActive(bool active) override;

    // Resolves kairn-helper: in system mode prefers root-owned /usr/lib/kairn/kairn-helper
    // (for Polkit policy auth_admin_keep), falling back to sibling build binary;
    // in user mode prefers sibling binary next to kairn executable.
    static QString resolveHelperBinary(bool systemMode, const QString &overridePath = {});

private slots:
    void onReadyReadStdout();
    void onReadyReadStderr();
    void onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void onProcessError(QProcess::ProcessError error);
    void onInactivityTimeout();

private:
    void startHelper(BrokerMode targetMode, const QString &configPath, const QString &polkitReason);
    void handleIncomingLine(const QByteArray &line);
    void failAllPending(int code, const QString &message);
    void resetInactivityTimer();
    void setConnectedState(bool connected);
    void setUnlockingState(bool unlocking);
    void setModeState(BrokerMode mode);

    QString m_helperBinaryOverride;
    QProcess *m_process = nullptr;
    BrokerMode m_mode = BrokerMode::Disconnected;
    bool m_connected = false;
    bool m_unlocking = false;
    bool m_jobActive = false;
    QString m_configPath;
    qint64 m_nextId = 1;
    QByteArray m_stdoutBuffer;
    QHash<qint64, Callback> m_pending;
    QTimer m_inactivityTimer;
};

} // namespace kairn
