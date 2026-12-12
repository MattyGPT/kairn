#pragma once

// Parsers for Kopia CLI 0.23.1 JSON and structured text outputs.
// Core-only (no GUI dependencies). Owned by engine-worker in Stage 2B.

#include "types.h"

#include <QByteArray>
#include <QList>
#include <QString>

namespace kairn {

class KopiaParser {
public:
    static RepoStatus parseRepoStatus(const QByteArray &json, QString *error = nullptr);
    static QList<SnapshotInfo> parseSnapshotList(const QByteArray &json, QString *error = nullptr);
    static QList<DirEntry> parseShowDirectory(const QByteArray &json, const QString &parentPath = {},
                                              QString *error = nullptr);
    static QList<DirEntry> parseLsOutput(const QByteArray &text, const QString &parentPath = {});
    static bool parseContentStats(const QByteArray &text, StorageStats *stats);
    static bool parseBlobStats(const QByteArray &text, StorageStats *stats);
    static MaintenanceInfo parseMaintenanceInfo(const QByteArray &json, QString *error = nullptr);
    static PolicyConfig parsePolicyShow(const QByteArray &json, const QString &target = QStringLiteral("global"),
                                        QString *error = nullptr);
    // Additive overload combining effective (`policy show --json`) and defined (`policy list --json`) objects.
    static PolicyConfig parsePolicyShow(const QByteArray &effectiveJson, const QByteArray &definedJson,
                                        const QString &target = QStringLiteral("global"), QString *error = nullptr);
    static QList<PolicyConfig> parsePolicyList(const QByteArray &json, QString *error = nullptr);
    static EstimateResult parseEstimateOutput(const QByteArray &text, const QString &sourcePath = {});
    static DiffResult parseDiffOutput(const QByteArray &text, const QString &snapshotA = {},
                                      const QString &snapshotB = {});
    static bool parseBackupProgressLine(const QString &line, JobProgress *progress);

    // Parses human-readable byte sizes such as "2.7 KB", "1.1 TB", "512 B", "4.5 MiB".
    static qint64 parseHumanBytes(const QString &text, bool *ok = nullptr);
};

} // namespace kairn
