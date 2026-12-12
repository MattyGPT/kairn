#include "rpc_protocol.h"

#include <QJsonDocument>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QSet>

namespace kairn {

namespace rpc {

QStringList allowedMethods() {
    return {
        methods::kPing,
        methods::kShutdown,
        methods::kRepoStatus,
        methods::kSnapshotList,
        methods::kSnapshotLs,
        methods::kSnapshotEstimate,
        methods::kSnapshotDiff,
        methods::kSnapshotPreview,
        methods::kSnapshotVersions,
        methods::kContentStats,
        methods::kBlobStats,
        methods::kMaintenanceInfo,
        methods::kPolicyShow,
        methods::kPolicyList,
        methods::kFailureLog,
        methods::kBackupStart,
        methods::kBackupCancel,
        methods::kRestoreRun,
        methods::kMountStart,
        methods::kMountStop,
        methods::kPolicySet,
        methods::kSnapshotPin,
        methods::kSnapshotDelete,
        methods::kMaintenanceRun,
        methods::kSnapshotVerify,
        methods::kSourcesApply,
        methods::kScheduleApply,
        methods::kScheduleSetPaused,
    };
}

bool isAllowedMethod(const QString &method) {
    static const QSet<QString> allowed = [] {
        const QStringList list = allowedMethods();
        return QSet<QString>(list.begin(), list.end());
    }();
    return allowed.contains(method);
}

} // namespace rpc

QByteArray RpcRequest::toLine() const {
    const QJsonObject obj{
        {"jsonrpc", QString::fromLatin1(rpc::kJsonRpcVersion)},
        {"id", id},
        {"method", method},
        {"params", params},
    };
    return QJsonDocument(obj).toJson(QJsonDocument::Compact) + '\n';
}

bool RpcRequest::parseLine(const QByteArray &line, RpcRequest *out, QString *error) {
    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(line.trimmed(), &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error)
            *error = QStringLiteral("Invalid JSON request: ") + parseErr.errorString();
        return false;
    }
    const QJsonObject obj = doc.object();
    if (obj.value("jsonrpc").toString() != QLatin1String(rpc::kJsonRpcVersion)
        || !obj.contains("id") || !obj.value("method").isString()) {
        if (error)
            *error = QStringLiteral("Missing required JSON-RPC 2.0 request fields.");
        return false;
    }
    if (out) {
        out->id = obj.value("id").toInteger();
        out->method = obj.value("method").toString();
        out->params = obj.value("params").toObject();
    }
    return true;
}

QJsonObject RpcError::toJson() const {
    QJsonObject obj{
        {"code", code},
        {"message", message},
    };
    if (!data.isUndefined() && !data.isNull())
        obj.insert("data", data);
    return obj;
}

RpcError RpcError::fromJson(const QJsonObject &obj) {
    RpcError err;
    err.code = obj.value("code").toInt();
    err.message = obj.value("message").toString();
    err.data = obj.value("data");
    return err;
}

RpcResponse RpcResponse::success(qint64 id, const QJsonValue &result) {
    RpcResponse r;
    r.id = id;
    r.ok = true;
    r.result = result;
    return r;
}

RpcResponse RpcResponse::failure(qint64 id, int code, const QString &message, const QJsonValue &data) {
    RpcResponse r;
    r.id = id;
    r.ok = false;
    r.error = RpcError{code, message, data};
    return r;
}

QByteArray RpcResponse::toLine() const {
    QJsonObject obj{
        {"jsonrpc", QString::fromLatin1(rpc::kJsonRpcVersion)},
        {"id", id},
    };
    if (ok)
        obj.insert("result", result);
    else
        obj.insert("error", error.toJson());
    return QJsonDocument(obj).toJson(QJsonDocument::Compact) + '\n';
}

bool RpcResponse::parseLine(const QByteArray &line, RpcResponse *out, QString *error) {
    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(line.trimmed(), &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error)
            *error = QStringLiteral("Invalid JSON response: ") + parseErr.errorString();
        return false;
    }
    const QJsonObject obj = doc.object();
    if (obj.value("jsonrpc").toString() != QLatin1String(rpc::kJsonRpcVersion) || !obj.contains("id")) {
        if (error)
            *error = QStringLiteral("Missing required JSON-RPC 2.0 response fields.");
        return false;
    }
    const bool hasResult = obj.contains("result");
    const bool hasError = obj.contains("error") && obj.value("error").isObject();
    if (hasResult == hasError) {
        if (error)
            *error = QStringLiteral("Response must contain exactly one of result or error.");
        return false;
    }
    if (out) {
        out->id = obj.value("id").toInteger();
        out->ok = hasResult;
        out->result = hasResult ? obj.value("result") : QJsonValue();
        out->error = hasError ? RpcError::fromJson(obj.value("error").toObject()) : RpcError();
    }
    return true;
}

QByteArray RpcNotification::toLine() const {
    const QJsonObject obj{
        {"jsonrpc", QString::fromLatin1(rpc::kJsonRpcVersion)},
        {"method", method},
        {"params", params},
    };
    return QJsonDocument(obj).toJson(QJsonDocument::Compact) + '\n';
}

bool RpcNotification::parseLine(const QByteArray &line, RpcNotification *out, QString *error) {
    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(line.trimmed(), &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error)
            *error = QStringLiteral("Invalid JSON notification: ") + parseErr.errorString();
        return false;
    }
    const QJsonObject obj = doc.object();
    if (obj.value("jsonrpc").toString() != QLatin1String(rpc::kJsonRpcVersion)
        || obj.contains("id") || !obj.value("method").isString()) {
        if (error)
            *error = QStringLiteral("Not a valid JSON-RPC 2.0 notification.");
        return false;
    }
    if (out) {
        out->method = obj.value("method").toString();
        out->params = obj.value("params").toObject();
    }
    return true;
}

namespace validate {

bool hasControlChars(const QString &s) {
    for (const QChar ch : s) {
        const ushort u = ch.unicode();
        if (u < 0x20 || u == 0x7f)
            return true;
    }
    return false;
}

bool isValidObjectId(const QString &id) {
    if (id.isEmpty() || id.size() > 4096 || id.startsWith('-') || hasControlChars(id))
        return false;
    // Kopia object IDs look like "k<hex>", "Ik<hex>", optionally followed by "/subpath".
    const QStringList segments = id.split('/');
    if (segments.isEmpty())
        return false;
    static const QRegularExpression headRe(QStringLiteral("^[A-Za-z0-9_.:]+$"));
    if (!headRe.match(segments.first()).hasMatch())
        return false;
    for (int i = 1; i < segments.size(); ++i) {
        if (segments[i] == QStringLiteral("..") || segments[i] == QStringLiteral("."))
            return false;
    }
    return true;
}

bool isValidManifestId(const QString &id) {
    if (id.isEmpty() || id.size() > 128 || id.startsWith('-') || hasControlChars(id))
        return false;
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9]+$"));
    return re.match(id).hasMatch();
}

bool isValidAbsolutePath(const QString &path) {
    if (path.isEmpty() || path.size() > 4096 || !path.startsWith('/') || hasControlChars(path))
        return false;
    const QStringList segments = path.split('/');
    for (const QString &seg : segments) {
        if (seg == QStringLiteral(".."))
            return false;
    }
    return true;
}

bool isValidConfigPath(const QString &path) {
    return isValidAbsolutePath(path);
}

bool isValidUnitName(const QString &unit) {
    if (unit.isEmpty() || unit.size() > 256 || unit.startsWith('-') || hasControlChars(unit))
        return false;
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_.@-]+\\.(service|timer)$"));
    return re.match(unit).hasMatch();
}

bool isValidPinName(const QString &pin) {
    if (pin.isEmpty() || pin.size() > 128 || pin.startsWith('-') || hasControlChars(pin))
        return false;
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_.:/@ -]+$"));
    return re.match(pin).hasMatch();
}

bool isValidCalendarExpr(const QString &expr) {
    if (expr.isEmpty() || expr.size() > 256 || expr.startsWith('-') || hasControlChars(expr))
        return false;
    return true;
}

bool isValidPolicyTarget(const QString &target) {
    if (target.isEmpty() || target.size() > 4096 || target.startsWith('-') || hasControlChars(target))
        return false;
    if (target == QStringLiteral("global") || target == QStringLiteral("(global)"))
        return true;
    if (target.startsWith('/'))
        return isValidAbsolutePath(target);
    // user@host:/path format
    const qsizetype colon = target.indexOf(':');
    if (colon <= 0)
        return false;
    const QString userHost = target.left(colon);
    const QString path = target.mid(colon + 1);
    static const QRegularExpression uhRe(QStringLiteral("^[A-Za-z0-9_.-]+@[A-Za-z0-9_.-]+$"));
    return uhRe.match(userHost).hasMatch() && (path.isEmpty() || isValidAbsolutePath(path));
}

} // namespace validate

} // namespace kairn
