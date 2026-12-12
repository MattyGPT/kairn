#include "kopia_parser.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QTimeZone>

#include <algorithm>
#include <cmath>

namespace kairn {

namespace {

QDateTime parseRfc3339(const QString &str) {
    if (str.isEmpty())
        return {};
    // Qt handles ISO 8601 with fractional seconds (up to ms/us/ns depending on Qt version).
    // Truncate sub-millisecond fractional digits if needed so parsing never fails on 9-digit nanoseconds.
    QDateTime dt = QDateTime::fromString(str, Qt::ISODateWithMs);
    if (dt.isValid())
        return dt;

    static const QRegularExpression fracRe(
        QStringLiteral(R"(^(\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2})\.(\d+)(Z|[+-]\d{2}:\d{2})$)"));
    const QRegularExpressionMatch m = fracRe.match(str);
    if (m.hasMatch()) {
        QString frac = m.captured(2);
        if (frac.size() > 3)
            frac = frac.left(3);
        else
            frac = frac.leftJustified(3, QLatin1Char('0'));
        const QString normalized = m.captured(1) + QLatin1Char('.') + frac + m.captured(3);
        dt = QDateTime::fromString(normalized, Qt::ISODateWithMs);
        if (dt.isValid())
            return dt;
    }
    return QDateTime::fromString(str, Qt::ISODate);
}

QString joinEntryPath(const QString &parentPath, const QString &name) {
    if (parentPath.isEmpty())
        return name;
    if (parentPath == QStringLiteral("/"))
        return QStringLiteral("/") + name;
    QString base = parentPath;
    while (base.endsWith(QLatin1Char('/')) && base.size() > 1)
        base.chop(1);
    return base + QLatin1Char('/') + name;
}

QString normalizeEntryType(const QString &rawType) {
    if (rawType == QStringLiteral("d") || rawType == QStringLiteral("dir"))
        return QStringLiteral("dir");
    if (rawType == QStringLiteral("s") || rawType == QStringLiteral("L") || rawType == QStringLiteral("l")
        || rawType == QStringLiteral("symlink"))
        return QStringLiteral("symlink");
    return QStringLiteral("file");
}

QStringList jsonArrayToStringList(const QJsonArray &arr) {
    QStringList out;
    out.reserve(arr.size());
    for (const QJsonValue &v : arr) {
        if (v.isString())
            out.append(v.toString());
    }
    return out;
}

QStringList parseTimesOfDay(const QJsonArray &arr) {
    QStringList out;
    for (const QJsonValue &v : arr) {
        if (v.isString()) {
            out.append(v.toString());
        } else if (v.isObject()) {
            const QJsonObject o = v.toObject();
            const int hour = o.value(QStringLiteral("hour")).toInt(-1);
            const int min = o.value(QStringLiteral("min")).toInt(0);
            if (hour >= 0 && hour <= 23 && min >= 0 && min <= 59) {
                out.append(QStringLiteral("%1:%2")
                               .arg(hour, 2, 10, QLatin1Char('0'))
                               .arg(min, 2, 10, QLatin1Char('0')));
            }
        }
    }
    return out;
}

void applyPolicyFields(const QJsonObject &obj, PolicyConfig *cfg, bool markOverridden) {
    if (!cfg)
        return;

    const QJsonObject retention = obj.value(QStringLiteral("retention")).toObject();
    if (retention.contains(QStringLiteral("keepLatest")) && !retention.value(QStringLiteral("keepLatest")).isNull()) {
        cfg->keepLatest = retention.value(QStringLiteral("keepLatest")).toInt();
        if (markOverridden)
            cfg->keepLatestOverridden = true;
    }
    if (retention.contains(QStringLiteral("keepHourly")) && !retention.value(QStringLiteral("keepHourly")).isNull()) {
        cfg->keepHourly = retention.value(QStringLiteral("keepHourly")).toInt();
        if (markOverridden)
            cfg->keepHourlyOverridden = true;
    }
    if (retention.contains(QStringLiteral("keepDaily")) && !retention.value(QStringLiteral("keepDaily")).isNull()) {
        cfg->keepDaily = retention.value(QStringLiteral("keepDaily")).toInt();
        if (markOverridden)
            cfg->keepDailyOverridden = true;
    }
    if (retention.contains(QStringLiteral("keepWeekly")) && !retention.value(QStringLiteral("keepWeekly")).isNull()) {
        cfg->keepWeekly = retention.value(QStringLiteral("keepWeekly")).toInt();
        if (markOverridden)
            cfg->keepWeeklyOverridden = true;
    }
    if (retention.contains(QStringLiteral("keepMonthly"))
        && !retention.value(QStringLiteral("keepMonthly")).isNull()) {
        cfg->keepMonthly = retention.value(QStringLiteral("keepMonthly")).toInt();
        if (markOverridden)
            cfg->keepMonthlyOverridden = true;
    }
    if (retention.contains(QStringLiteral("keepAnnual")) && !retention.value(QStringLiteral("keepAnnual")).isNull()) {
        cfg->keepAnnual = retention.value(QStringLiteral("keepAnnual")).toInt();
        if (markOverridden)
            cfg->keepAnnualOverridden = true;
    }

    const QJsonObject files = obj.value(QStringLiteral("files")).toObject();
    if (files.contains(QStringLiteral("ignore")) && files.value(QStringLiteral("ignore")).isArray()) {
        cfg->ignoreRules = jsonArrayToStringList(files.value(QStringLiteral("ignore")).toArray());
        if (markOverridden)
            cfg->ignoreRulesOverridden = true;
    }
    if (files.contains(QStringLiteral("ignoreDotFiles")) && files.value(QStringLiteral("ignoreDotFiles")).isArray()) {
        cfg->dotIgnoreFiles = jsonArrayToStringList(files.value(QStringLiteral("ignoreDotFiles")).toArray());
        if (markOverridden)
            cfg->dotIgnoreFilesOverridden = true;
    }
    if (files.contains(QStringLiteral("noParentIgnoreRules"))
        && !files.value(QStringLiteral("noParentIgnoreRules")).isNull()) {
        cfg->noParentIgnoreRules = files.value(QStringLiteral("noParentIgnoreRules")).toBool();
    }
    if (files.contains(QStringLiteral("ignoreCacheDirs"))
        && !files.value(QStringLiteral("ignoreCacheDirs")).isNull()) {
        cfg->ignoreCacheDirs = files.value(QStringLiteral("ignoreCacheDirs")).toBool();
        if (markOverridden)
            cfg->ignoreCacheDirsOverridden = true;
    }

    const QJsonObject compression = obj.value(QStringLiteral("compression")).toObject();
    if (compression.contains(QStringLiteral("compressorName"))
        && !compression.value(QStringLiteral("compressorName")).isNull()) {
        cfg->compressor = compression.value(QStringLiteral("compressorName")).toString();
        if (markOverridden)
            cfg->compressorOverridden = true;
    }

    const QJsonObject scheduling = obj.value(QStringLiteral("scheduling")).toObject();
    if (scheduling.contains(QStringLiteral("intervalSeconds"))
        && !scheduling.value(QStringLiteral("intervalSeconds")).isNull()) {
        cfg->intervalSeconds = scheduling.value(QStringLiteral("intervalSeconds")).toInt();
        if (markOverridden)
            cfg->intervalOverridden = true;
    }
    if (scheduling.contains(QStringLiteral("timeOfDay")) && scheduling.value(QStringLiteral("timeOfDay")).isArray()) {
        cfg->timesOfDay = parseTimesOfDay(scheduling.value(QStringLiteral("timeOfDay")).toArray());
        if (markOverridden)
            cfg->timesOfDayOverridden = true;
    }
}

void markOverridesFromDefined(const QJsonObject &defined, PolicyConfig *cfg) {
    if (!cfg || defined.isEmpty())
        return;

    const QJsonObject retention = defined.value(QStringLiteral("retention")).toObject();
    cfg->keepLatestOverridden =
        retention.contains(QStringLiteral("keepLatest")) && !retention.value(QStringLiteral("keepLatest")).isNull();
    cfg->keepHourlyOverridden =
        retention.contains(QStringLiteral("keepHourly")) && !retention.value(QStringLiteral("keepHourly")).isNull();
    cfg->keepDailyOverridden =
        retention.contains(QStringLiteral("keepDaily")) && !retention.value(QStringLiteral("keepDaily")).isNull();
    cfg->keepWeeklyOverridden =
        retention.contains(QStringLiteral("keepWeekly")) && !retention.value(QStringLiteral("keepWeekly")).isNull();
    cfg->keepMonthlyOverridden =
        retention.contains(QStringLiteral("keepMonthly")) && !retention.value(QStringLiteral("keepMonthly")).isNull();
    cfg->keepAnnualOverridden =
        retention.contains(QStringLiteral("keepAnnual")) && !retention.value(QStringLiteral("keepAnnual")).isNull();

    const QJsonObject files = defined.value(QStringLiteral("files")).toObject();
    cfg->ignoreRulesOverridden =
        files.contains(QStringLiteral("ignore")) && files.value(QStringLiteral("ignore")).isArray();
    cfg->dotIgnoreFilesOverridden =
        files.contains(QStringLiteral("ignoreDotFiles")) && files.value(QStringLiteral("ignoreDotFiles")).isArray();
    cfg->ignoreCacheDirsOverridden =
        files.contains(QStringLiteral("ignoreCacheDirs")) && !files.value(QStringLiteral("ignoreCacheDirs")).isNull();

    const QJsonObject compression = defined.value(QStringLiteral("compression")).toObject();
    cfg->compressorOverridden = compression.contains(QStringLiteral("compressorName"))
        && !compression.value(QStringLiteral("compressorName")).isNull();

    const QJsonObject scheduling = defined.value(QStringLiteral("scheduling")).toObject();
    cfg->intervalOverridden = scheduling.contains(QStringLiteral("intervalSeconds"))
        && !scheduling.value(QStringLiteral("intervalSeconds")).isNull();
    cfg->timesOfDayOverridden =
        scheduling.contains(QStringLiteral("timeOfDay")) && scheduling.value(QStringLiteral("timeOfDay")).isArray();
}

void updateStorageRatios(StorageStats *stats) {
    if (!stats)
        return;
    if (stats->uniqueLogicalBytes > 0 && stats->packedBytes > 0) {
        stats->compressionRatio =
            static_cast<double>(stats->uniqueLogicalBytes) / static_cast<double>(stats->packedBytes);
    }
    if (stats->logicalBytes > 0 && stats->uniqueLogicalBytes > 0) {
        stats->dedupRatio =
            static_cast<double>(stats->logicalBytes) / static_cast<double>(stats->uniqueLogicalBytes);
    }
    const qint64 baseline = stats->logicalBytes > 0 ? stats->logicalBytes : stats->uniqueLogicalBytes;
    const qint64 effectiveStored = stats->storedBlobBytes > 0 ? stats->storedBlobBytes : stats->packedBytes;
    if (baseline > 0 && effectiveStored >= 0) {
        const double saved = (1.0 - (static_cast<double>(effectiveStored) / static_cast<double>(baseline))) * 100.0;
        stats->savingsPercent = std::round(saved * 10.0) / 10.0;
    }
}

bool isFullMaintenanceTask(const QString &taskName) {
    return taskName.startsWith(QStringLiteral("full-")) || taskName == QStringLiteral("snapshot-gc");
}

} // namespace

qint64 KopiaParser::parseHumanBytes(const QString &text, bool *ok) {
    if (ok)
        *ok = false;
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return 0;

    static const QRegularExpression re(QStringLiteral(R"(^([0-9]+(?:\.[0-9]+)?)\s*([A-Za-z]*)$)"));
    const QRegularExpressionMatch m = re.match(trimmed);
    if (!m.hasMatch())
        return 0;

    bool numOk = false;
    const double val = m.captured(1).toDouble(&numOk);
    if (!numOk)
        return 0;

    const QString unit = m.captured(2).toUpper();
    double mult = 1.0;
    if (unit.isEmpty() || unit == QStringLiteral("B"))
        mult = 1.0;
    else if (unit == QStringLiteral("KB") || unit == QStringLiteral("K"))
        mult = 1000.0;
    else if (unit == QStringLiteral("KIB"))
        mult = 1024.0;
    else if (unit == QStringLiteral("MB") || unit == QStringLiteral("M"))
        mult = 1e6;
    else if (unit == QStringLiteral("MIB"))
        mult = 1024.0 * 1024.0;
    else if (unit == QStringLiteral("GB") || unit == QStringLiteral("G"))
        mult = 1e9;
    else if (unit == QStringLiteral("GIB"))
        mult = 1024.0 * 1024.0 * 1024.0;
    else if (unit == QStringLiteral("TB") || unit == QStringLiteral("T"))
        mult = 1e12;
    else if (unit == QStringLiteral("TIB"))
        mult = 1024.0 * 1024.0 * 1024.0 * 1024.0;
    else if (unit == QStringLiteral("PB"))
        mult = 1e15;
    else if (unit == QStringLiteral("PIB"))
        mult = 1024.0 * 1024.0 * 1024.0 * 1024.0 * 1024.0;
    else
        return 0;

    if (ok)
        *ok = true;
    return static_cast<qint64>(std::llround(val * mult));
}

RepoStatus KopiaParser::parseRepoStatus(const QByteArray &json, QString *error) {
    RepoStatus status;
    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(json.trimmed(), &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
        status.connected = false;
        status.error = QStringLiteral("Failed to parse repository status JSON: ") + parseErr.errorString();
        if (error)
            *error = status.error;
        return status;
    }

    const QJsonObject root = doc.object();
    if (root.contains(QStringLiteral("error")) && !root.value(QStringLiteral("error")).toString().isEmpty()) {
        status.connected = false;
        status.error = root.value(QStringLiteral("error")).toString();
        if (error)
            *error = status.error;
        return status;
    }

    status.configFile = root.value(QStringLiteral("configFile")).toString();
    const QJsonObject storage = root.value(QStringLiteral("storage")).toObject();
    status.storageType = storage.value(QStringLiteral("type")).toString();

    const QJsonObject clientOpts = root.value(QStringLiteral("clientOptions")).toObject();
    status.hostname = clientOpts.value(QStringLiteral("hostname")).toString();
    status.username = clientOpts.value(QStringLiteral("username")).toString();
    status.storageDescription = clientOpts.value(QStringLiteral("description")).toString();
    status.readOnly = clientOpts.value(QStringLiteral("readonly")).toBool(
        root.value(QStringLiteral("readonly")).toBool(false));

    if (status.storageDescription.isEmpty()) {
        const QJsonObject scfg = storage.value(QStringLiteral("config")).toObject();
        if (scfg.contains(QStringLiteral("bucket"))) {
            const QString endpoint = scfg.value(QStringLiteral("endpoint")).toString();
            const QString bucket = scfg.value(QStringLiteral("bucket")).toString();
            status.storageDescription =
                endpoint.isEmpty() ? bucket : (endpoint + QLatin1Char('/') + bucket);
        } else if (scfg.contains(QStringLiteral("path"))) {
            status.storageDescription = scfg.value(QStringLiteral("path")).toString();
        }
    }

    const QJsonObject contentFmt = root.value(QStringLiteral("contentFormat")).toObject();
    status.hashAlgorithm = contentFmt.value(QStringLiteral("hash")).toString();
    status.encryptionAlgorithm = contentFmt.value(QStringLiteral("encryption")).toString();
    if (contentFmt.contains(QStringLiteral("version"))) {
        const QJsonValue ver = contentFmt.value(QStringLiteral("version"));
        status.formatVersion = ver.isString() ? ver.toString() : QString::number(ver.toInt());
    }

    const QJsonObject objFmt = root.value(QStringLiteral("objectFormat")).toObject();
    status.splitter = objFmt.value(QStringLiteral("splitter")).toString();

    status.connected = !status.storageType.isEmpty() || !status.configFile.isEmpty();
    if (!status.connected) {
        status.error = QStringLiteral("Repository status JSON missing storage and configFile fields.");
        if (error)
            *error = status.error;
    }
    return status;
}

QList<SnapshotInfo> KopiaParser::parseSnapshotList(const QByteArray &json, QString *error) {
    QList<SnapshotInfo> result;
    const QByteArray trimmed = json.trimmed();
    if (trimmed.isEmpty() || trimmed == "null")
        return result;

    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(trimmed, &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isArray()) {
        if (error)
            *error = QStringLiteral("Failed to parse snapshot list JSON: ") + parseErr.errorString();
        return result;
    }

    const QJsonArray arr = doc.array();
    result.reserve(arr.size());

    // Track latest snapshot index per source (user@host:path).
    QHash<QString, int> latestIndexBySource;

    for (const QJsonValue &val : arr) {
        if (!val.isObject())
            continue;
        const QJsonObject o = val.toObject();
        SnapshotInfo snap;
        snap.id = o.value(QStringLiteral("id")).toString();
        snap.description = o.value(QStringLiteral("description")).toString();

        const QJsonObject src = o.value(QStringLiteral("source")).toObject();
        snap.sourceUser = src.value(QStringLiteral("userName")).toString();
        snap.sourceHost = src.value(QStringLiteral("host")).toString();
        snap.sourcePath = src.value(QStringLiteral("path")).toString();

        snap.startTime = parseRfc3339(o.value(QStringLiteral("startTime")).toString());
        snap.endTime = parseRfc3339(o.value(QStringLiteral("endTime")).toString());
        if (snap.startTime.isValid() && snap.endTime.isValid())
            snap.durationSec = qMax<qint64>(0, snap.startTime.secsTo(snap.endTime));

        const QJsonObject rootEntry = o.value(QStringLiteral("rootEntry")).toObject();
        snap.rootObjectId = rootEntry.value(QStringLiteral("obj")).toString();
        const QJsonObject summ = rootEntry.value(QStringLiteral("summ")).toObject();

        const QJsonObject stats = o.value(QStringLiteral("stats")).toObject();
        snap.totalSizeBytes = stats.contains(QStringLiteral("totalSize"))
            ? stats.value(QStringLiteral("totalSize")).toInteger()
            : summ.value(QStringLiteral("size")).toInteger();
        snap.totalFileCount = stats.contains(QStringLiteral("fileCount"))
            ? stats.value(QStringLiteral("fileCount")).toInteger()
            : summ.value(QStringLiteral("files")).toInteger();
        snap.totalDirCount = stats.contains(QStringLiteral("dirCount"))
            ? stats.value(QStringLiteral("dirCount")).toInteger()
            : summ.value(QStringLiteral("dirs")).toInteger();
        snap.cachedFiles = stats.value(QStringLiteral("cachedFiles")).toInteger();
        snap.hashedFiles = stats.value(QStringLiteral("nonCachedFiles")).toInteger();
        snap.errorCount = stats.contains(QStringLiteral("errorCount"))
            ? stats.value(QStringLiteral("errorCount")).toInteger()
            : summ.value(QStringLiteral("numFailed")).toInteger();

        const QJsonObject storageStats = o.value(QStringLiteral("storageStats")).toObject();
        const QJsonObject newData = storageStats.value(QStringLiteral("newData")).toObject();
        if (newData.contains(QStringLiteral("packedContentBytes")))
            snap.newDataBytes = newData.value(QStringLiteral("packedContentBytes")).toInteger();
        else if (newData.contains(QStringLiteral("originalContentBytes")))
            snap.newDataBytes = newData.value(QStringLiteral("originalContentBytes")).toInteger();
        else if (newData.contains(QStringLiteral("objectBytes")))
            snap.newDataBytes = newData.value(QStringLiteral("objectBytes")).toInteger();

        const QString incompleteReason = o.value(QStringLiteral("incompleteReason")).toString();
        snap.incomplete = !incompleteReason.isEmpty() || o.value(QStringLiteral("incomplete")).toBool(false);

        snap.pins = jsonArrayToStringList(o.value(QStringLiteral("pins")).toArray());
        snap.retentionReasons = jsonArrayToStringList(o.value(QStringLiteral("retentionReason")).toArray());

        const QJsonObject tagsObj = o.value(QStringLiteral("tags")).toObject();
        for (auto it = tagsObj.begin(); it != tagsObj.end(); ++it)
            snap.tags.insert(it.key(), it.value().toVariant());

        if (snap.retentionReasons.contains(QStringLiteral("latest-1")))
            snap.isLatest = true;

        const QString sourceKey =
            snap.sourceUser + QLatin1Char('@') + snap.sourceHost + QLatin1Char(':') + snap.sourcePath;
        const int idx = result.size();
        result.append(snap);

        auto it = latestIndexBySource.find(sourceKey);
        if (it == latestIndexBySource.end()) {
            latestIndexBySource.insert(sourceKey, idx);
        } else if (snap.startTime.isValid()
                   && (!result[it.value()].startTime.isValid()
                       || snap.startTime > result[it.value()].startTime)) {
            it.value() = idx;
        }
    }

    for (auto it = latestIndexBySource.begin(); it != latestIndexBySource.end(); ++it)
        result[it.value()].isLatest = true;

    return result;
}

QList<DirEntry> KopiaParser::parseShowDirectory(const QByteArray &json, const QString &parentPath, QString *error) {
    QList<DirEntry> entries;
    const QByteArray trimmed = json.trimmed();
    if (trimmed.isEmpty())
        return entries;

    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(trimmed, &parseErr);
    if (parseErr.error != QJsonParseError::NoError) {
        if (error)
            *error = QStringLiteral("Failed to parse directory JSON: ") + parseErr.errorString();
        return entries;
    }

    QJsonArray arr;
    if (doc.isObject()) {
        const QJsonObject root = doc.object();
        if (root.contains(QStringLiteral("entries")) && root.value(QStringLiteral("entries")).isArray()) {
            arr = root.value(QStringLiteral("entries")).toArray();
        } else if (!root.contains(QStringLiteral("stream"))) {
            if (error)
                *error = QStringLiteral("Directory JSON missing 'entries' array.");
            return entries;
        }
    } else if (doc.isArray()) {
        arr = doc.array();
    } else {
        if (error)
            *error = QStringLiteral("Unexpected JSON type for directory listing.");
        return entries;
    }

    entries.reserve(arr.size());
    for (const QJsonValue &val : arr) {
        if (!val.isObject())
            continue;
        const QJsonObject o = val.toObject();
        DirEntry e;
        e.name = o.value(QStringLiteral("name")).toString();
        if (e.name.isEmpty())
            continue;
        e.type = normalizeEntryType(o.value(QStringLiteral("type")).toString());
        e.fullPath = joinEntryPath(parentPath, e.name);
        e.objectId = o.value(QStringLiteral("obj")).toString();
        if (o.contains(QStringLiteral("size"))) {
            e.sizeBytes = o.value(QStringLiteral("size")).toInteger();
        } else if (o.contains(QStringLiteral("summ"))) {
            e.sizeBytes = o.value(QStringLiteral("summ")).toObject().value(QStringLiteral("size")).toInteger();
        }
        e.modTime = parseRfc3339(o.value(QStringLiteral("mtime")).toString());
        e.permissions = o.value(QStringLiteral("mode")).toString();
        e.uid = o.value(QStringLiteral("uid")).toInt();
        e.gid = o.value(QStringLiteral("gid")).toInt();
        e.symlinkTarget = o.value(QStringLiteral("symlinkTarget")).toString();
        entries.append(e);
    }

    return entries;
}

QList<DirEntry> KopiaParser::parseLsOutput(const QByteArray &text, const QString &parentPath) {
    QList<DirEntry> entries;
    const QString str = QString::fromUtf8(text);
    const QStringList lines = str.split(QLatin1Char('\n'));

    // Format from `kopia ls -l -o`:
    // drwxr-xr-x           13 2026-12-12 11:36:23 EST k2bd11cc43bc13e95a71c7b302c0f271a  sub dir/
    // -rw-r--r--         1700 2026-12-12 11:36:23 EST 1b3792e2f6c788557137710981d5b9c9   added.txt
    // Lrwxrwxrwx           15 2026-12-12 11:36:23 EST d570dcc3584d250393b9b3fef6e5621e   link.txt
    static const QRegularExpression withObjRe(QStringLiteral(
        R"(^([dLl\-cbps][rwxstST\-]{9,})\s+(\d+)\s+(\d{4}-\d{2}-\d{2}\s+\d{2}:\d{2}:\d{2})\s+(\S+)\s+([A-Za-z0-9_.:]+)\s+(.+)$)"));
    // Fallback without -o (object ID omitted):
    static const QRegularExpression withoutObjRe(QStringLiteral(
        R"(^([dLl\-cbps][rwxstST\-]{9,})\s+(\d+)\s+(\d{4}-\d{2}-\d{2}\s+\d{2}:\d{2}:\d{2})\s+(\S+)\s+(.+)$)"));

    for (const QString &rawLine : lines) {
        const QString line = rawLine.endsWith(QLatin1Char('\r')) ? rawLine.chopped(1) : rawLine;
        if (line.trimmed().isEmpty())
            continue;

        DirEntry e;
        QString rawName;
        QString dateStr;
        QString tzStr;

        QRegularExpressionMatch m = withObjRe.match(line);
        if (m.hasMatch()) {
            e.permissions = m.captured(1);
            e.sizeBytes = m.captured(2).toLongLong();
            dateStr = m.captured(3);
            tzStr = m.captured(4);
            e.objectId = m.captured(5);
            rawName = m.captured(6);
        } else {
            m = withoutObjRe.match(line);
            if (!m.hasMatch())
                continue;
            e.permissions = m.captured(1);
            e.sizeBytes = m.captured(2).toLongLong();
            dateStr = m.captured(3);
            tzStr = m.captured(4);
            rawName = m.captured(5);
        }

        const QChar modeFirst = e.permissions.at(0);
        if (modeFirst == QLatin1Char('d'))
            e.type = QStringLiteral("dir");
        else if (modeFirst == QLatin1Char('L') || modeFirst == QLatin1Char('l'))
            e.type = QStringLiteral("symlink");
        else
            e.type = QStringLiteral("file");

        if (e.type == QStringLiteral("dir") && rawName.endsWith(QLatin1Char('/')))
            rawName.chop(1);

        if (e.type == QStringLiteral("symlink")) {
            const qsizetype arrow = rawName.indexOf(QStringLiteral(" -> "));
            if (arrow > 0) {
                e.symlinkTarget = rawName.mid(arrow + 4);
                rawName = rawName.left(arrow);
            }
        }

        e.name = rawName;
        e.fullPath = joinEntryPath(parentPath, e.name);

        QDateTime dt = QDateTime::fromString(dateStr, QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        if (dt.isValid()) {
            if (tzStr == QStringLiteral("UTC") || tzStr == QStringLiteral("GMT") || tzStr == QStringLiteral("Z")) {
                dt.setTimeZone(QTimeZone::utc());
            } else {
                const QTimeZone tz(tzStr.toUtf8());
                if (tz.isValid())
                    dt.setTimeZone(tz);
            }
            e.modTime = dt;
        }

        entries.append(e);
    }

    return entries;
}

bool KopiaParser::parseContentStats(const QByteArray &text, StorageStats *stats) {
    if (!stats)
        return false;

    const QString str = QString::fromUtf8(text);
    static const QRegularExpression countRe(QStringLiteral(R"(^[ \t]*Count:[ \t]*(\d+))"),
                                            QRegularExpression::MultilineOption);
    static const QRegularExpression totalBytesRe(QStringLiteral(R"(^[ \t]*Total Bytes:[ \t]*([0-9.]+(?:[ \t]*[A-Za-z]+)?))"),
                                                 QRegularExpression::MultilineOption);
    static const QRegularExpression totalPackedRe(QStringLiteral(R"(^[ \t]*Total Packed:[ \t]*([0-9.]+(?:[ \t]*[A-Za-z]+)?))"),
                                                  QRegularExpression::MultilineOption);

    bool matchedAny = false;

    if (const auto m = countRe.match(str); m.hasMatch()) {
        stats->contentCount = m.captured(1).toLongLong();
        matchedAny = true;
    }
    if (const auto m = totalBytesRe.match(str); m.hasMatch()) {
        bool ok = false;
        const qint64 bytes = parseHumanBytes(m.captured(1), &ok);
        if (ok) {
            stats->uniqueLogicalBytes = bytes;
            matchedAny = true;
        }
    }
    if (const auto m = totalPackedRe.match(str); m.hasMatch()) {
        bool ok = false;
        const qint64 packed = parseHumanBytes(m.captured(1), &ok);
        if (ok) {
            stats->packedBytes = packed;
            matchedAny = true;
        }
    }

    if (matchedAny)
        updateStorageRatios(stats);

    return matchedAny;
}

bool KopiaParser::parseBlobStats(const QByteArray &text, StorageStats *stats) {
    if (!stats)
        return false;

    const QString str = QString::fromUtf8(text);
    static const QRegularExpression countRe(QStringLiteral(R"(^[ \t]*Count:[ \t]*(\d+))"),
                                            QRegularExpression::MultilineOption);
    static const QRegularExpression totalRe(QStringLiteral(R"(^[ \t]*Total:[ \t]*([0-9.]+(?:[ \t]*[A-Za-z]+)?))"),
                                            QRegularExpression::MultilineOption);

    bool matchedAny = false;

    if (const auto m = countRe.match(str); m.hasMatch()) {
        stats->blobCount = m.captured(1).toLongLong();
        matchedAny = true;
    }
    if (const auto m = totalRe.match(str); m.hasMatch()) {
        bool ok = false;
        const qint64 total = parseHumanBytes(m.captured(1), &ok);
        if (ok) {
            stats->storedBlobBytes = total;
            matchedAny = true;
        }
    }

    if (matchedAny)
        updateStorageRatios(stats);

    return matchedAny;
}

MaintenanceInfo KopiaParser::parseMaintenanceInfo(const QByteArray &json, QString *error) {
    MaintenanceInfo info;
    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(json.trimmed(), &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error)
            *error = QStringLiteral("Failed to parse maintenance info JSON: ") + parseErr.errorString();
        return info;
    }

    const QJsonObject root = doc.object();
    info.owner = root.value(QStringLiteral("owner")).toString();

    const QJsonObject quick = root.value(QStringLiteral("quick")).toObject();
    info.quickEnabled = quick.value(QStringLiteral("enabled")).toBool(false);
    info.quickIntervalSec = static_cast<int>(quick.value(QStringLiteral("interval")).toInteger() / 1000000000LL);

    const QJsonObject full = root.value(QStringLiteral("full")).toObject();
    info.fullEnabled = full.value(QStringLiteral("enabled")).toBool(false);
    info.fullIntervalSec = static_cast<int>(full.value(QStringLiteral("interval")).toInteger() / 1000000000LL);

    const QJsonObject schedule = root.value(QStringLiteral("schedule")).toObject();
    info.nextQuickRun = parseRfc3339(schedule.value(QStringLiteral("nextQuickMaintenance")).toString());
    info.nextFullRun = parseRfc3339(schedule.value(QStringLiteral("nextFullMaintenance")).toString());

    const QJsonObject runs = schedule.value(QStringLiteral("runs")).toObject();
    for (auto it = runs.begin(); it != runs.end(); ++it) {
        const QString taskName = it.key();
        const QJsonArray arr = it.value().toArray();
        const bool isFull = isFullMaintenanceTask(taskName);

        for (const QJsonValue &runVal : arr) {
            if (!runVal.isObject())
                continue;
            const QJsonObject r = runVal.toObject();
            QDateTime ts = parseRfc3339(r.value(QStringLiteral("end")).toString());
            if (!ts.isValid())
                ts = parseRfc3339(r.value(QStringLiteral("start")).toString());
            if (!ts.isValid())
                continue;

            const bool ok = r.value(QStringLiteral("success")).toBool(false);
            const QString errMsg = r.value(QStringLiteral("error")).toString();
            const QString resultStr = ok ? QStringLiteral("success")
                                         : (errMsg.isEmpty() ? QStringLiteral("failed") : errMsg);

            if (isFull) {
                if (!info.lastFullRun.isValid() || ts > info.lastFullRun) {
                    info.lastFullRun = ts;
                    info.lastFullResult = resultStr;
                }
            } else {
                if (!info.lastQuickRun.isValid() || ts > info.lastQuickRun) {
                    info.lastQuickRun = ts;
                    info.lastQuickResult = resultStr;
                }
            }
        }
    }

    return info;
}

PolicyConfig KopiaParser::parsePolicyShow(const QByteArray &json, const QString &target, QString *error) {
    PolicyConfig cfg;
    cfg.target = target.isEmpty() ? QStringLiteral("global") : target;
    cfg.isGlobal = (cfg.target == QStringLiteral("global") || cfg.target == QStringLiteral("(global)"));

    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(json.trimmed(), &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error)
            *error = QStringLiteral("Failed to parse policy JSON: ") + parseErr.errorString();
        return cfg;
    }

    const QJsonObject root = doc.object();
    // Support both combined {effective, defined} wrapper and raw Kopia CLI policy JSON.
    if (root.contains(QStringLiteral("effective")) || root.contains(QStringLiteral("defined"))
        || root.contains(QStringLiteral("definition"))) {
        const QJsonObject eff = root.value(QStringLiteral("effective")).toObject();
        const QJsonObject def = root.contains(QStringLiteral("defined"))
            ? root.value(QStringLiteral("defined")).toObject()
            : root.value(QStringLiteral("definition")).toObject();
        cfg.rawEffective = eff;
        cfg.rawDefined = def;
        applyPolicyFields(eff, &cfg, false);
        applyPolicyFields(def, &cfg, false);
        markOverridesFromDefined(def, &cfg);
        return cfg;
    }

    cfg.rawEffective = root;
    // Direct `policy show --json` output gives the effective policy; if this is the global policy,
    // its fields are defined on global; for non-global without a separate `defined` object, only
    // mark overrides if the caller passes the defined object via the 2-arg overload or `policy list`.
    applyPolicyFields(root, &cfg, cfg.isGlobal);
    if (cfg.isGlobal)
        cfg.rawDefined = root;
    return cfg;
}

PolicyConfig KopiaParser::parsePolicyShow(const QByteArray &effectiveJson, const QByteArray &definedJson,
                                          const QString &target, QString *error) {
    PolicyConfig cfg = parsePolicyShow(effectiveJson, target, error);
    if (definedJson.trimmed().isEmpty())
        return cfg;

    QJsonParseError parseErr;
    const QJsonDocument defDoc = QJsonDocument::fromJson(definedJson.trimmed(), &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !defDoc.isObject()) {
        if (error && error->isEmpty())
            *error = QStringLiteral("Failed to parse defined policy JSON: ") + parseErr.errorString();
        return cfg;
    }

    const QJsonObject defObj = defDoc.object();
    cfg.rawDefined = defObj;
    applyPolicyFields(defObj, &cfg, false);
    markOverridesFromDefined(defObj, &cfg);
    return cfg;
}

QList<PolicyConfig> KopiaParser::parsePolicyList(const QByteArray &json, QString *error) {
    QList<PolicyConfig> list;
    const QByteArray trimmed = json.trimmed();
    if (trimmed.isEmpty() || trimmed == "null")
        return list;

    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(trimmed, &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isArray()) {
        if (error)
            *error = QStringLiteral("Failed to parse policy list JSON: ") + parseErr.errorString();
        return list;
    }

    const QJsonArray arr = doc.array();
    list.reserve(arr.size());
    for (const QJsonValue &val : arr) {
        if (!val.isObject())
            continue;
        const QJsonObject obj = val.toObject();
        const QJsonObject t = obj.value(QStringLiteral("target")).toObject();
        const QString user = t.value(QStringLiteral("userName")).toString();
        const QString host = t.value(QStringLiteral("host")).toString();
        const QString path = t.value(QStringLiteral("path")).toString();

        PolicyConfig cfg;
        if (user.isEmpty() && host.isEmpty() && path.isEmpty()) {
            cfg.target = QStringLiteral("global");
            cfg.isGlobal = true;
        } else if (!user.isEmpty() && !host.isEmpty()) {
            cfg.target = path.isEmpty() ? (user + QLatin1Char('@') + host)
                                        : (user + QLatin1Char('@') + host + QLatin1Char(':') + path);
            cfg.isGlobal = false;
        } else {
            cfg.target = !path.isEmpty() ? path : (user + QLatin1Char('@') + host);
            cfg.isGlobal = false;
        }

        cfg.rawDefined = obj;
        applyPolicyFields(obj, &cfg, true);
        markOverridesFromDefined(obj, &cfg);
        list.append(cfg);
    }

    return list;
}

EstimateResult KopiaParser::parseEstimateOutput(const QByteArray &text, const QString &sourcePath) {
    EstimateResult res;
    res.sourcePath = sourcePath;
    res.rawOutput = QString::fromUtf8(text);

    static const QRegularExpression incRe(
        QStringLiteral(R"(Snapshot includes\s+(\d+)\s+file\(s\),\s*total size\s+([0-9.]+\s*[A-Za-z]+))"));
    static const QRegularExpression excFilesRe(
        QStringLiteral(R"(Snapshot excludes\s+(\d+)\s+file\(s\),\s*total size\s+([0-9.]+\s*[A-Za-z]+))"));
    static const QRegularExpression excDirsRe(
        QStringLiteral(R"(Snapshot excludes\s+(\d+)\s+director(?:y|ies))"));
    static const QRegularExpression errRe(QStringLiteral(R"(Encountered\s+(\d+)\s+error\(s\))"));
    static const QRegularExpression uploadRe(QStringLiteral(R"(Estimated upload time:\s*(.+)$)"));

    enum class Section { None, Included, ExcludedFiles, ExcludedDirs };
    Section section = Section::None;

    const QStringList lines = res.rawOutput.split(QLatin1Char('\n'));
    for (const QString &rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty())
            continue;

        if (const auto m = incRe.match(line); m.hasMatch()) {
            res.includedFiles = m.captured(1).toLongLong();
            res.includedBytes = parseHumanBytes(m.captured(2));
            section = Section::Included;
            continue;
        }
        if (line.startsWith(QStringLiteral("Snapshot includes no files"))) {
            res.includedFiles = 0;
            res.includedBytes = 0;
            section = Section::Included;
            continue;
        }
        if (const auto m = excFilesRe.match(line); m.hasMatch()) {
            res.excludedFiles = m.captured(1).toLongLong();
            res.excludedBytes = parseHumanBytes(m.captured(2));
            section = Section::ExcludedFiles;
            continue;
        }
        if (line.startsWith(QStringLiteral("Snapshot excludes no files"))) {
            res.excludedFiles = 0;
            res.excludedBytes = 0;
            section = Section::None;
            continue;
        }
        if (const auto m = excDirsRe.match(line); m.hasMatch()) {
            res.excludedDirs = m.captured(1).toLongLong();
            section = Section::ExcludedDirs;
            continue;
        }
        if (line.startsWith(QStringLiteral("Snapshot excludes no directories"))) {
            res.excludedDirs = 0;
            section = Section::None;
            continue;
        }
        if (const auto m = errRe.match(line); m.hasMatch()) {
            res.errorCount = m.captured(1).toLongLong();
            continue;
        }
        if (const auto m = uploadRe.match(line); m.hasMatch()) {
            res.estimatedUploadTime = m.captured(1).trimmed();
            section = Section::None;
            continue;
        }

        if ((section == Section::ExcludedFiles || section == Section::ExcludedDirs)
            && line.startsWith(QStringLiteral("- "))) {
            QString item = line.mid(2).trimmed();
            if (section == Section::ExcludedFiles) {
                // Format: "- skip.tmp - 3 KB"
                const qsizetype sep = item.lastIndexOf(QStringLiteral(" - "));
                if (sep > 0)
                    item = item.left(sep).trimmed();
            }
            if (!item.isEmpty() && res.sampleExcluded.size() < 50)
                res.sampleExcluded.append(item);
        }
    }

    return res;
}

DiffResult KopiaParser::parseDiffOutput(const QByteArray &text, const QString &snapshotA, const QString &snapshotB) {
    DiffResult res;
    res.snapshotA = snapshotA;
    res.snapshotB = snapshotB;

    const QString str = QString::fromUtf8(text);
    const QStringList lines = str.split(QLatin1Char('\n'));
    bool parsedStatsJson = false;

    for (const QString &rawLine : lines) {
        const QString trimmed = rawLine.trimmed();
        if (trimmed.isEmpty())
            continue;

        if (trimmed.startsWith(QLatin1Char('{')) && trimmed.endsWith(QLatin1Char('}'))) {
            QJsonParseError err;
            const QJsonDocument doc = QJsonDocument::fromJson(trimmed.toUtf8(), &err);
            if (err.error == QJsonParseError::NoError && doc.isObject()) {
                const QJsonObject obj = doc.object();
                if (obj.contains(QStringLiteral("fileEntries")) || obj.contains(QStringLiteral("directoryEntries"))) {
                    const QJsonObject fe = obj.value(QStringLiteral("fileEntries")).toObject();
                    const QJsonObject de = obj.value(QStringLiteral("directoryEntries")).toObject();
                    res.filesAdded = fe.value(QStringLiteral("added")).toInteger();
                    res.filesRemoved = fe.value(QStringLiteral("removed")).toInteger();
                    res.filesModified = fe.value(QStringLiteral("modified")).toInteger();
                    res.dirsAdded = de.value(QStringLiteral("added")).toInteger();
                    res.dirsRemoved = de.value(QStringLiteral("removed")).toInteger();
                    parsedStatsJson = true;
                    continue;
                }
            }
        }

        res.lines.append(trimmed);
    }

    if (!parsedStatsJson) {
        for (const QString &line : res.lines) {
            if (line.startsWith(QStringLiteral("added file ")))
                ++res.filesAdded;
            else if (line.startsWith(QStringLiteral("removed file ")))
                ++res.filesRemoved;
            else if (line.startsWith(QStringLiteral("changed ")))
                ++res.filesModified;
            else if (line.startsWith(QStringLiteral("added directory ")))
                ++res.dirsAdded;
            else if (line.startsWith(QStringLiteral("removed directory ")))
                ++res.dirsRemoved;
        }
    }

    return res;
}

bool KopiaParser::parseBackupProgressLine(const QString &line, JobProgress *progress) {
    if (!progress)
        return false;

    const QString trimmed = line.trimmed();
    if (trimmed.isEmpty())
        return false;

    // 1. "Snapshotting root@workstation:/home ..."
    static const QRegularExpression snapRe(QStringLiteral(R"(^Snapshotting\s+([^:\s]+:)?(.+?)\s*\.\.\.$)"));
    if (const auto m = snapRe.match(trimmed); m.hasMatch()) {
        progress->state = QStringLiteral("running");
        progress->currentPath = m.captured(2).trimmed();
        progress->message = trimmed;
        return true;
    }

    // 2. Kopia CLI live progress:
    // "* 0 hashing, 123 hashed (45.2 MB), 456 cached (1.2 GB), uploaded 12.3 MB, estimated 2.5 GB (51.2%) 1m20s left"
    static const QRegularExpression cliProgRe(QStringLiteral(
        R"((\d+)\s+hashed\s*\(([^)]+)\),\s*(\d+)\s+cached\s*\(([^)]+)\)(?:,\s*uploaded\s+([0-9.]+\s*[A-Za-z]+))?(?:,\s*estimated\s+([0-9.]+\s*[A-Za-z]+)\s*\(([0-9.]+)%\))?)"));
    if (const auto m = cliProgRe.match(trimmed); m.hasMatch()) {
        progress->state = QStringLiteral("running");
        const qint64 hashedCount = m.captured(1).toLongLong();
        const qint64 hashedBytes = parseHumanBytes(m.captured(2));
        const qint64 cachedCount = m.captured(3).toLongLong();
        const qint64 cachedBytes = parseHumanBytes(m.captured(4));
        progress->filesProcessed = hashedCount + cachedCount;
        progress->bytesProcessed = hashedBytes + cachedBytes;
        if (!m.captured(6).isEmpty())
            progress->totalBytes = parseHumanBytes(m.captured(6));
        if (!m.captured(7).isEmpty())
            progress->percent = m.captured(7).toDouble();
        progress->message = trimmed;
        return true;
    }

    // 3. Restore / generic progress: "Processed 120 (45.2 MB) of 200 (100 MB) 45.2%"
    static const QRegularExpression procRe(QStringLiteral(
        R"(Processed\s+(\d+)\s*\(([^)]+)\)(?:\s+of\s+\d+\s*\(([^)]+)\))?(?:.*?([0-9.]+)%)?)"));
    if (const auto m = procRe.match(trimmed); m.hasMatch()) {
        progress->state = QStringLiteral("running");
        progress->filesProcessed = m.captured(1).toLongLong();
        progress->bytesProcessed = parseHumanBytes(m.captured(2));
        if (!m.captured(3).isEmpty())
            progress->totalBytes = parseHumanBytes(m.captured(3));
        if (!m.captured(4).isEmpty())
            progress->percent = m.captured(4).toDouble();
        progress->message = trimmed;
        return true;
    }

    // 4. Created snapshot completion line.
    if (trimmed.startsWith(QStringLiteral("Created snapshot with root "))) {
        progress->message = trimmed;
        return true;
    }

    return false;
}

} // namespace kairn
