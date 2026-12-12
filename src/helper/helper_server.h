#pragma once

// Core-only JSON-RPC 2.0 server for kairn-helper (zero QtGui/Qml dependencies).
// Runs over stdin/stdout pipes in user or system mode. Owned by helper-worker in Stage 2B.

#include "core/rpc_protocol.h"
#include "core/types.h"

#include <QObject>
#include <QString>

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

    // Processes a single JSON-RPC request line and returns a response.
    RpcResponse handleRequest(const RpcRequest &request);

    // Starts reading newline-delimited JSON-RPC requests from stdin and writing
    // responses/notifications to stdout until stdin EOF or helper.shutdown.
    int runEventLoop();

signals:
    void shutdownRequested();

private:
    Mode m_mode = Mode::User;
    QString m_configPath;
};

} // namespace kairn
