#include "kopia_parser.h"

namespace kairn {

RepoStatus KopiaParser::parseRepoStatus(const QByteArray &, QString *) { return {}; }
QList<SnapshotInfo> KopiaParser::parseSnapshotList(const QByteArray &, QString *) { return {}; }
QList<DirEntry> KopiaParser::parseShowDirectory(const QByteArray &, const QString &, QString *) { return {}; }
QList<DirEntry> KopiaParser::parseLsOutput(const QByteArray &, const QString &) { return {}; }
bool KopiaParser::parseContentStats(const QByteArray &, StorageStats *) { return false; }
bool KopiaParser::parseBlobStats(const QByteArray &, StorageStats *) { return false; }
MaintenanceInfo KopiaParser::parseMaintenanceInfo(const QByteArray &, QString *) { return {}; }
PolicyConfig KopiaParser::parsePolicyShow(const QByteArray &, const QString &target, QString *) {
    PolicyConfig cfg;
    cfg.target = target;
    cfg.isGlobal = (target == QStringLiteral("global") || target == QStringLiteral("(global)"));
    return cfg;
}
QList<PolicyConfig> KopiaParser::parsePolicyList(const QByteArray &, QString *) { return {}; }
EstimateResult KopiaParser::parseEstimateOutput(const QByteArray &, const QString &sourcePath) {
    EstimateResult r;
    r.sourcePath = sourcePath;
    return r;
}
DiffResult KopiaParser::parseDiffOutput(const QByteArray &, const QString &snapshotA, const QString &snapshotB) {
    DiffResult d;
    d.snapshotA = snapshotA;
    d.snapshotB = snapshotB;
    return d;
}
bool KopiaParser::parseBackupProgressLine(const QString &, JobProgress *) { return false; }

} // namespace kairn
