#include "helper_server.h"

#include <QCoreApplication>
#include <QJsonObject>

namespace kairn {

HelperServer::HelperServer(Mode mode, const QString &configPath, QObject *parent)
    : QObject(parent), m_mode(mode), m_configPath(configPath) {}

HelperServer::~HelperServer() = default;

RpcResponse HelperServer::handleRequest(const RpcRequest &request) {
    if (!rpc::isAllowedMethod(request.method)) {
        return RpcResponse::failure(request.id, rpc::kErrMethodNotFound,
                                    QStringLiteral("Method not allowed: ") + request.method);
    }
    if (request.method == QLatin1String(rpc::methods::kPing)) {
        return RpcResponse::success(request.id, QJsonObject{
                                                    {"ok", true},
                                                    {"mode", m_mode == Mode::System ? "system" : "user"},
                                                    {"configPath", m_configPath},
                                                });
    }
    if (request.method == QLatin1String(rpc::methods::kShutdown)) {
        emit shutdownRequested();
        return RpcResponse::success(request.id, QJsonObject{{"shutdown", true}});
    }
    return RpcResponse::failure(request.id, rpc::kErrInternal,
                                QStringLiteral("Method not implemented yet: ") + request.method);
}

int HelperServer::runEventLoop() {
    return 0;
}

} // namespace kairn
