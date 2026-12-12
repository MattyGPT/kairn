#pragma once

// Frozen JSON-RPC 2.0 protocol contract between kairn GUI and kairn-helper over
// newline-delimited stdin/stdout pipes. Core-only (no GUI dependencies).

#include <QByteArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringList>

namespace kairn {

namespace rpc {

inline constexpr auto kJsonRpcVersion = "2.0";

// Standard JSON-RPC 2.0 and Kairn application error codes.
inline constexpr int kErrParse = -32700;
inline constexpr int kErrInvalidRequest = -32600;
inline constexpr int kErrMethodNotFound = -32601;
inline constexpr int kErrInvalidParams = -32602;
inline constexpr int kErrInternal = -32603;
inline constexpr int kErrUnauthorized = -32001;
inline constexpr int kErrBusy = -32002;
inline constexpr int kErrValidation = -32003;
inline constexpr int kErrKopiaFailed = -32004;
inline constexpr int kErrCancelled = -32005;
inline constexpr int kErrNotFound = -32006;
inline constexpr int kErrDiskSpace = -32007;

namespace methods {

// Lifecycle
inline constexpr auto kPing = "helper.ping";
inline constexpr auto kShutdown = "helper.shutdown";

// Read-only allowlisted verbs
inline constexpr auto kRepoStatus = "repo.status";
inline constexpr auto kSnapshotList = "snapshot.list";
inline constexpr auto kSnapshotLs = "snapshot.ls";
inline constexpr auto kSnapshotEstimate = "snapshot.estimate";
inline constexpr auto kSnapshotDiff = "snapshot.diff";
inline constexpr auto kSnapshotPreview = "snapshot.preview";
inline constexpr auto kSnapshotVersions = "snapshot.versions";
inline constexpr auto kContentStats = "content.stats";
inline constexpr auto kBlobStats = "blob.stats";
inline constexpr auto kMaintenanceInfo = "maintenance.info";
inline constexpr auto kPolicyShow = "policy.show";
inline constexpr auto kPolicyList = "policy.list";
inline constexpr auto kFailureLog = "failure.log";

// Mutating / action allowlisted verbs (serialized in-helper)
inline constexpr auto kBackupStart = "backup.start";
inline constexpr auto kBackupCancel = "backup.cancel";
inline constexpr auto kRestoreRun = "restore.run";
inline constexpr auto kMountStart = "mount.start";
inline constexpr auto kMountStop = "mount.stop";
inline constexpr auto kPolicySet = "policy.set";
inline constexpr auto kSnapshotPin = "snapshot.pin";
inline constexpr auto kSnapshotDelete = "snapshot.delete";
inline constexpr auto kMaintenanceRun = "maintenance.run";
inline constexpr auto kSnapshotVerify = "snapshot.verify";
inline constexpr auto kSourcesApply = "sources.apply";
inline constexpr auto kScheduleApply = "schedule.apply";
inline constexpr auto kScheduleSetPaused = "schedule.setPaused";

} // namespace methods

namespace notifications {

inline constexpr auto kJobProgress = "job.progress";
inline constexpr auto kJobFinished = "job.finished";
inline constexpr auto kHelperLog = "helper.log";
inline constexpr auto kMountStateChanged = "mount.stateChanged";

} // namespace notifications

QStringList allowedMethods();
bool isAllowedMethod(const QString &method);

} // namespace rpc

struct RpcRequest {
    qint64 id = 0;
    QString method;
    QJsonObject params;

    QByteArray toLine() const;
    static bool parseLine(const QByteArray &line, RpcRequest *out, QString *error = nullptr);
};

struct RpcError {
    int code = 0;
    QString message;
    QJsonValue data;

    QJsonObject toJson() const;
    static RpcError fromJson(const QJsonObject &obj);
};

struct RpcResponse {
    qint64 id = 0;
    bool ok = false;
    QJsonValue result;
    RpcError error;

    static RpcResponse success(qint64 id, const QJsonValue &result = QJsonObject());
    static RpcResponse failure(qint64 id, int code, const QString &message, const QJsonValue &data = {});

    QByteArray toLine() const;
    static bool parseLine(const QByteArray &line, RpcResponse *out, QString *error = nullptr);
};

struct RpcNotification {
    QString method;
    QJsonObject params;

    QByteArray toLine() const;
    static bool parseLine(const QByteArray &line, RpcNotification *out, QString *error = nullptr);
};

// Strict input validation helpers used by kairn-helper to prevent flag injection,
// path traversal, and control-character smuggling.
namespace validate {

bool hasControlChars(const QString &s);
bool isValidObjectId(const QString &id);
bool isValidManifestId(const QString &id);
bool isValidAbsolutePath(const QString &path);
bool isValidConfigPath(const QString &path);
bool isValidUnitName(const QString &unit);
bool isValidPinName(const QString &pin);
bool isValidCalendarExpr(const QString &expr);
bool isValidPolicyTarget(const QString &target);

} // namespace validate

} // namespace kairn
