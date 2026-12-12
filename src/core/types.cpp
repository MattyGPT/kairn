#include "types.h"

namespace kairn {

namespace {

QJsonArray toJsonArray(const QStringList &list) {
    QJsonArray arr;
    for (const QString &s : list)
        arr.append(s);
    return arr;
}

QStringList fromJsonStringList(const QJsonValue &val) {
    QStringList list;
    for (const QJsonValue &v : val.toArray())
        if (v.isString())
            list.append(v.toString());
    return list;
}

QString toIso(const QDateTime &dt) {
    return dt.isValid() ? dt.toUTC().toString(Qt::ISODateWithMs) : QString();
}

QDateTime fromIso(const QJsonValue &val) {
    const QString s = val.toString();
    return s.isEmpty() ? QDateTime() : QDateTime::fromString(s, Qt::ISODateWithMs);
}

} // namespace

QString profileModeToString(ProfileMode mode) {
    return mode == ProfileMode::System ? QStringLiteral("system") : QStringLiteral("user");
}

ProfileMode profileModeFromString(const QString &str) {
    return str == QStringLiteral("system") ? ProfileMode::System : ProfileMode::User;
}

QJsonObject Profile::toJson() const {
    return {
        {"id", id},
        {"name", name},
        {"mode", profileModeToString(mode)},
        {"configPath", configPath},
        {"serviceName", serviceName},
        {"timerName", timerName},
        {"wrapperScriptPath", wrapperScriptPath},
        {"failureLogPath", failureLogPath},
        {"managedSources", toJsonArray(managedSources)},
        {"autoDiscovered", autoDiscovered},
        {"readOnlyWrapper", readOnlyWrapper},
    };
}

Profile Profile::fromJson(const QJsonObject &obj) {
    Profile p;
    p.id = obj.value("id").toString();
    p.name = obj.value("name").toString();
    p.mode = profileModeFromString(obj.value("mode").toString());
    p.configPath = obj.value("configPath").toString();
    p.serviceName = obj.value("serviceName").toString();
    p.timerName = obj.value("timerName").toString();
    p.wrapperScriptPath = obj.value("wrapperScriptPath").toString();
    p.failureLogPath = obj.value("failureLogPath").toString();
    p.managedSources = fromJsonStringList(obj.value("managedSources"));
    p.autoDiscovered = obj.value("autoDiscovered").toBool();
    p.readOnlyWrapper = obj.value("readOnlyWrapper").toBool();
    return p;
}

QJsonObject RepoStatus::toJson() const {
    return {
        {"connected", connected},
        {"configFile", configFile},
        {"storageType", storageType},
        {"storageDescription", storageDescription},
        {"hostname", hostname},
        {"username", username},
        {"hashAlgorithm", hashAlgorithm},
        {"encryptionAlgorithm", encryptionAlgorithm},
        {"splitter", splitter},
        {"formatVersion", formatVersion},
        {"readOnly", readOnly},
        {"error", error},
    };
}

RepoStatus RepoStatus::fromJson(const QJsonObject &obj) {
    RepoStatus s;
    s.connected = obj.value("connected").toBool();
    s.configFile = obj.value("configFile").toString();
    s.storageType = obj.value("storageType").toString();
    s.storageDescription = obj.value("storageDescription").toString();
    s.hostname = obj.value("hostname").toString();
    s.username = obj.value("username").toString();
    s.hashAlgorithm = obj.value("hashAlgorithm").toString();
    s.encryptionAlgorithm = obj.value("encryptionAlgorithm").toString();
    s.splitter = obj.value("splitter").toString();
    s.formatVersion = obj.value("formatVersion").toString();
    s.readOnly = obj.value("readOnly").toBool();
    s.error = obj.value("error").toString();
    return s;
}

QJsonObject SystemdStatus::toJson() const {
    return {
        {"available", available},
        {"serviceName", serviceName},
        {"serviceActiveState", serviceActiveState},
        {"serviceSubState", serviceSubState},
        {"serviceResult", serviceResult},
        {"lastTriggerTime", toIso(lastTriggerTime)},
        {"lastFinishTime", toIso(lastFinishTime)},
        {"lastDurationSec", lastDurationSec},
        {"timerName", timerName},
        {"timerEnabled", timerEnabled},
        {"timerPaused", timerPaused},
        {"timerActiveState", timerActiveState},
        {"onCalendar", onCalendar},
        {"randomizedDelay", randomizedDelay},
        {"persistent", persistent},
        {"nextRunTime", toIso(nextRunTime)},
        {"nextRunPreviews", toJsonArray(nextRunPreviews)},
        {"niceLevel", niceLevel},
        {"ioSchedulingClass", ioSchedulingClass},
    };
}

SystemdStatus SystemdStatus::fromJson(const QJsonObject &obj) {
    SystemdStatus s;
    s.available = obj.value("available").toBool();
    s.serviceName = obj.value("serviceName").toString();
    s.serviceActiveState = obj.value("serviceActiveState").toString();
    s.serviceSubState = obj.value("serviceSubState").toString();
    s.serviceResult = obj.value("serviceResult").toString();
    s.lastTriggerTime = fromIso(obj.value("lastTriggerTime"));
    s.lastFinishTime = fromIso(obj.value("lastFinishTime"));
    s.lastDurationSec = obj.value("lastDurationSec").toInteger();
    s.timerName = obj.value("timerName").toString();
    s.timerEnabled = obj.value("timerEnabled").toBool();
    s.timerPaused = obj.value("timerPaused").toBool();
    s.timerActiveState = obj.value("timerActiveState").toString();
    s.onCalendar = obj.value("onCalendar").toString();
    s.randomizedDelay = obj.value("randomizedDelay").toString();
    s.persistent = obj.value("persistent").toBool();
    s.nextRunTime = fromIso(obj.value("nextRunTime"));
    s.nextRunPreviews = fromJsonStringList(obj.value("nextRunPreviews"));
    s.niceLevel = obj.value("niceLevel").toInt();
    s.ioSchedulingClass = obj.value("ioSchedulingClass").toString();
    return s;
}

QString mountStateToString(MountState state) {
    switch (state) {
    case MountState::Mounted:
        return QStringLiteral("mounted");
    case MountState::OfflineSafely:
        return QStringLiteral("offline_safely");
    case MountState::PathMissing:
        return QStringLiteral("path_missing");
    case MountState::Unknown:
        return QStringLiteral("unknown");
    }
    return QStringLiteral("unknown");
}

MountState mountStateFromString(const QString &str) {
    if (str == QStringLiteral("mounted"))
        return MountState::Mounted;
    if (str == QStringLiteral("offline_safely"))
        return MountState::OfflineSafely;
    if (str == QStringLiteral("path_missing"))
        return MountState::PathMissing;
    return MountState::Unknown;
}

QJsonObject MountHealth::toJson() const {
    return {
        {"mountPoint", mountPoint},
        {"host", host},
        {"port", port},
        {"expectedSource", expectedSource},
        {"fsType", fsType},
        {"state", mountStateToString(state)},
        {"hostReachable", hostReachable},
        {"mounted", mounted},
        {"missingPaths", toJsonArray(missingPaths)},
        {"detail", detail},
    };
}

MountHealth MountHealth::fromJson(const QJsonObject &obj) {
    MountHealth h;
    h.mountPoint = obj.value("mountPoint").toString();
    h.host = obj.value("host").toString();
    h.port = obj.value("port").toInt(2049);
    h.expectedSource = obj.value("expectedSource").toString();
    h.fsType = obj.value("fsType").toString();
    h.state = mountStateFromString(obj.value("state").toString());
    h.hostReachable = obj.value("hostReachable").toBool();
    h.mounted = obj.value("mounted").toBool();
    h.missingPaths = fromJsonStringList(obj.value("missingPaths"));
    h.detail = obj.value("detail").toString();
    return h;
}

QJsonObject SourceEntry::toJson() const {
    return {
        {"path", path},
        {"userName", userName},
        {"hostName", hostName},
        {"isNetworkOrRemovable", isNetworkOrRemovable},
        {"skipWhenOffline", skipWhenOffline},
        {"mountPoint", mountPoint},
        {"healthState", mountStateToString(healthState)},
        {"existsLocally", existsLocally},
        {"snapshotCount", snapshotCount},
        {"latestSizeBytes", latestSizeBytes},
        {"latestSnapshotTime", toIso(latestSnapshotTime)},
        {"latestSnapshotId", latestSnapshotId},
    };
}

SourceEntry SourceEntry::fromJson(const QJsonObject &obj) {
    SourceEntry e;
    e.path = obj.value("path").toString();
    e.userName = obj.value("userName").toString();
    e.hostName = obj.value("hostName").toString();
    e.isNetworkOrRemovable = obj.value("isNetworkOrRemovable").toBool();
    e.skipWhenOffline = obj.value("skipWhenOffline").toBool();
    e.mountPoint = obj.value("mountPoint").toString();
    e.healthState = mountStateFromString(obj.value("healthState").toString());
    e.existsLocally = obj.value("existsLocally").toBool(true);
    e.snapshotCount = obj.value("snapshotCount").toInt();
    e.latestSizeBytes = obj.value("latestSizeBytes").toInteger();
    e.latestSnapshotTime = fromIso(obj.value("latestSnapshotTime"));
    e.latestSnapshotId = obj.value("latestSnapshotId").toString();
    return e;
}

QJsonObject WrapperConfig::toJson() const {
    return {
        {"filePath", filePath},
        {"valid", valid},
        {"editable", editable},
        {"parseError", parseError},
        {"configPath", configPath},
        {"synologyHost", synologyHost},
        {"synologyMount", synologyMount},
        {"synologySource", synologySource},
        {"localPaths", toJsonArray(localPaths)},
        {"synologyPaths", toJsonArray(synologyPaths)},
    };
}

WrapperConfig WrapperConfig::fromJson(const QJsonObject &obj) {
    WrapperConfig w;
    w.filePath = obj.value("filePath").toString();
    w.valid = obj.value("valid").toBool();
    w.editable = obj.value("editable").toBool();
    w.parseError = obj.value("parseError").toString();
    w.configPath = obj.value("configPath").toString();
    w.synologyHost = obj.value("synologyHost").toString();
    w.synologyMount = obj.value("synologyMount").toString();
    w.synologySource = obj.value("synologySource").toString();
    w.localPaths = fromJsonStringList(obj.value("localPaths"));
    w.synologyPaths = fromJsonStringList(obj.value("synologyPaths"));
    return w;
}

QJsonObject SnapshotInfo::toJson() const {
    return {
        {"id", id},
        {"rootObjectId", rootObjectId},
        {"sourcePath", sourcePath},
        {"sourceUser", sourceUser},
        {"sourceHost", sourceHost},
        {"startTime", toIso(startTime)},
        {"endTime", toIso(endTime)},
        {"durationSec", durationSec},
        {"totalSizeBytes", totalSizeBytes},
        {"totalFileCount", totalFileCount},
        {"totalDirCount", totalDirCount},
        {"newDataBytes", newDataBytes},
        {"cachedFiles", cachedFiles},
        {"hashedFiles", hashedFiles},
        {"errorCount", errorCount},
        {"incomplete", incomplete},
        {"isLatest", isLatest},
        {"pins", toJsonArray(pins)},
        {"retentionReasons", toJsonArray(retentionReasons)},
        {"tags", QJsonObject::fromVariantMap(tags)},
        {"description", description},
    };
}

SnapshotInfo SnapshotInfo::fromJson(const QJsonObject &obj) {
    SnapshotInfo s;
    s.id = obj.value("id").toString();
    s.rootObjectId = obj.value("rootObjectId").toString();
    s.sourcePath = obj.value("sourcePath").toString();
    s.sourceUser = obj.value("sourceUser").toString();
    s.sourceHost = obj.value("sourceHost").toString();
    s.startTime = fromIso(obj.value("startTime"));
    s.endTime = fromIso(obj.value("endTime"));
    s.durationSec = obj.value("durationSec").toInteger();
    s.totalSizeBytes = obj.value("totalSizeBytes").toInteger();
    s.totalFileCount = obj.value("totalFileCount").toInteger();
    s.totalDirCount = obj.value("totalDirCount").toInteger();
    s.newDataBytes = obj.value("newDataBytes").toInteger();
    s.cachedFiles = obj.value("cachedFiles").toInteger();
    s.hashedFiles = obj.value("hashedFiles").toInteger();
    s.errorCount = obj.value("errorCount").toInteger();
    s.incomplete = obj.value("incomplete").toBool();
    s.isLatest = obj.value("isLatest").toBool();
    s.pins = fromJsonStringList(obj.value("pins"));
    s.retentionReasons = fromJsonStringList(obj.value("retentionReasons"));
    s.tags = obj.value("tags").toObject().toVariantMap();
    s.description = obj.value("description").toString();
    return s;
}

QJsonObject DirEntry::toJson() const {
    return {
        {"name", name},
        {"fullPath", fullPath},
        {"objectId", objectId},
        {"type", type},
        {"sizeBytes", sizeBytes},
        {"modTime", toIso(modTime)},
        {"permissions", permissions},
        {"uid", uid},
        {"gid", gid},
        {"symlinkTarget", symlinkTarget},
    };
}

DirEntry DirEntry::fromJson(const QJsonObject &obj) {
    DirEntry e;
    e.name = obj.value("name").toString();
    e.fullPath = obj.value("fullPath").toString();
    e.objectId = obj.value("objectId").toString();
    e.type = obj.value("type").toString();
    e.sizeBytes = obj.value("sizeBytes").toInteger();
    e.modTime = fromIso(obj.value("modTime"));
    e.permissions = obj.value("permissions").toString();
    e.uid = obj.value("uid").toInt();
    e.gid = obj.value("gid").toInt();
    e.symlinkTarget = obj.value("symlinkTarget").toString();
    return e;
}

QJsonObject FileVersion::toJson() const {
    return {
        {"snapshotId", snapshotId},
        {"rootObjectId", rootObjectId},
        {"objectId", objectId},
        {"snapshotTime", toIso(snapshotTime)},
        {"modTime", toIso(modTime)},
        {"sizeBytes", sizeBytes},
        {"changedFromPrevious", changedFromPrevious},
        {"pins", toJsonArray(pins)},
    };
}

FileVersion FileVersion::fromJson(const QJsonObject &obj) {
    FileVersion v;
    v.snapshotId = obj.value("snapshotId").toString();
    v.rootObjectId = obj.value("rootObjectId").toString();
    v.objectId = obj.value("objectId").toString();
    v.snapshotTime = fromIso(obj.value("snapshotTime"));
    v.modTime = fromIso(obj.value("modTime"));
    v.sizeBytes = obj.value("sizeBytes").toInteger();
    v.changedFromPrevious = obj.value("changedFromPrevious").toBool();
    v.pins = fromJsonStringList(obj.value("pins"));
    return v;
}

QJsonObject SourceFootprint::toJson() const {
    return {
        {"sourcePath", sourcePath},
        {"logicalBytes", logicalBytes},
        {"storedBytes", storedBytes},
        {"snapshotCount", snapshotCount},
    };
}

SourceFootprint SourceFootprint::fromJson(const QJsonObject &obj) {
    SourceFootprint f;
    f.sourcePath = obj.value("sourcePath").toString();
    f.logicalBytes = obj.value("logicalBytes").toInteger();
    f.storedBytes = obj.value("storedBytes").toInteger();
    f.snapshotCount = obj.value("snapshotCount").toInt();
    return f;
}

QJsonObject StorageTrendPoint::toJson() const {
    return {
        {"timestamp", toIso(timestamp)},
        {"logicalBytes", logicalBytes},
        {"storedBytes", storedBytes},
        {"newBytes", newBytes},
    };
}

StorageTrendPoint StorageTrendPoint::fromJson(const QJsonObject &obj) {
    StorageTrendPoint p;
    p.timestamp = fromIso(obj.value("timestamp"));
    p.logicalBytes = obj.value("logicalBytes").toInteger();
    p.storedBytes = obj.value("storedBytes").toInteger();
    p.newBytes = obj.value("newBytes").toInteger();
    return p;
}

QJsonObject StorageStats::toJson() const {
    QJsonArray sourcesArr;
    for (const auto &s : perSource)
        sourcesArr.append(s.toJson());
    QJsonArray trendArr;
    for (const auto &t : trend)
        trendArr.append(t.toJson());
    return {
        {"logicalBytes", logicalBytes},
        {"uniqueLogicalBytes", uniqueLogicalBytes},
        {"packedBytes", packedBytes},
        {"storedBlobBytes", storedBlobBytes},
        {"contentCount", contentCount},
        {"blobCount", blobCount},
        {"savingsPercent", savingsPercent},
        {"dedupRatio", dedupRatio},
        {"compressionRatio", compressionRatio},
        {"perSource", sourcesArr},
        {"trend", trendArr},
    };
}

StorageStats StorageStats::fromJson(const QJsonObject &obj) {
    StorageStats s;
    s.logicalBytes = obj.value("logicalBytes").toInteger();
    s.uniqueLogicalBytes = obj.value("uniqueLogicalBytes").toInteger();
    s.packedBytes = obj.value("packedBytes").toInteger();
    s.storedBlobBytes = obj.value("storedBlobBytes").toInteger();
    s.contentCount = obj.value("contentCount").toInteger();
    s.blobCount = obj.value("blobCount").toInteger();
    s.savingsPercent = obj.value("savingsPercent").toDouble();
    s.dedupRatio = obj.value("dedupRatio").toDouble(1.0);
    s.compressionRatio = obj.value("compressionRatio").toDouble(1.0);
    for (const QJsonValue &v : obj.value("perSource").toArray())
        s.perSource.append(SourceFootprint::fromJson(v.toObject()));
    for (const QJsonValue &v : obj.value("trend").toArray())
        s.trend.append(StorageTrendPoint::fromJson(v.toObject()));
    return s;
}

QJsonObject PolicyConfig::toJson() const {
    return {
        {"target", target},
        {"isGlobal", isGlobal},
        {"keepLatest", keepLatest},
        {"keepLatestOverridden", keepLatestOverridden},
        {"keepHourly", keepHourly},
        {"keepHourlyOverridden", keepHourlyOverridden},
        {"keepDaily", keepDaily},
        {"keepDailyOverridden", keepDailyOverridden},
        {"keepWeekly", keepWeekly},
        {"keepWeeklyOverridden", keepWeeklyOverridden},
        {"keepMonthly", keepMonthly},
        {"keepMonthlyOverridden", keepMonthlyOverridden},
        {"keepAnnual", keepAnnual},
        {"keepAnnualOverridden", keepAnnualOverridden},
        {"ignoreRules", toJsonArray(ignoreRules)},
        {"ignoreRulesOverridden", ignoreRulesOverridden},
        {"dotIgnoreFiles", toJsonArray(dotIgnoreFiles)},
        {"dotIgnoreFilesOverridden", dotIgnoreFilesOverridden},
        {"noParentIgnoreRules", noParentIgnoreRules},
        {"ignoreCacheDirs", ignoreCacheDirs},
        {"ignoreCacheDirsOverridden", ignoreCacheDirsOverridden},
        {"compressor", compressor},
        {"compressorOverridden", compressorOverridden},
        {"intervalSeconds", intervalSeconds},
        {"intervalOverridden", intervalOverridden},
        {"timesOfDay", toJsonArray(timesOfDay)},
        {"timesOfDayOverridden", timesOfDayOverridden},
        {"rawEffective", rawEffective},
        {"rawDefined", rawDefined},
    };
}

PolicyConfig PolicyConfig::fromJson(const QJsonObject &obj) {
    PolicyConfig p;
    p.target = obj.value("target").toString(QStringLiteral("global"));
    p.isGlobal = obj.value("isGlobal").toBool(true);
    p.keepLatest = obj.value("keepLatest").toInt(10);
    p.keepLatestOverridden = obj.value("keepLatestOverridden").toBool();
    p.keepHourly = obj.value("keepHourly").toInt(48);
    p.keepHourlyOverridden = obj.value("keepHourlyOverridden").toBool();
    p.keepDaily = obj.value("keepDaily").toInt(7);
    p.keepDailyOverridden = obj.value("keepDailyOverridden").toBool();
    p.keepWeekly = obj.value("keepWeekly").toInt(4);
    p.keepWeeklyOverridden = obj.value("keepWeeklyOverridden").toBool();
    p.keepMonthly = obj.value("keepMonthly").toInt(24);
    p.keepMonthlyOverridden = obj.value("keepMonthlyOverridden").toBool();
    p.keepAnnual = obj.value("keepAnnual").toInt(3);
    p.keepAnnualOverridden = obj.value("keepAnnualOverridden").toBool();
    p.ignoreRules = fromJsonStringList(obj.value("ignoreRules"));
    p.ignoreRulesOverridden = obj.value("ignoreRulesOverridden").toBool();
    p.dotIgnoreFiles = fromJsonStringList(obj.value("dotIgnoreFiles"));
    p.dotIgnoreFilesOverridden = obj.value("dotIgnoreFilesOverridden").toBool();
    p.noParentIgnoreRules = obj.value("noParentIgnoreRules").toBool();
    p.ignoreCacheDirs = obj.value("ignoreCacheDirs").toBool(true);
    p.ignoreCacheDirsOverridden = obj.value("ignoreCacheDirsOverridden").toBool();
    p.compressor = obj.value("compressor").toString();
    p.compressorOverridden = obj.value("compressorOverridden").toBool();
    p.intervalSeconds = obj.value("intervalSeconds").toInt();
    p.intervalOverridden = obj.value("intervalOverridden").toBool();
    p.timesOfDay = fromJsonStringList(obj.value("timesOfDay"));
    p.timesOfDayOverridden = obj.value("timesOfDayOverridden").toBool();
    p.rawEffective = obj.value("rawEffective").toObject();
    p.rawDefined = obj.value("rawDefined").toObject();
    return p;
}

QJsonObject MaintenanceInfo::toJson() const {
    return {
        {"owner", owner},
        {"quickEnabled", quickEnabled},
        {"quickIntervalSec", quickIntervalSec},
        {"lastQuickRun", toIso(lastQuickRun)},
        {"nextQuickRun", toIso(nextQuickRun)},
        {"fullEnabled", fullEnabled},
        {"fullIntervalSec", fullIntervalSec},
        {"lastFullRun", toIso(lastFullRun)},
        {"nextFullRun", toIso(nextFullRun)},
        {"lastQuickResult", lastQuickResult},
        {"lastFullResult", lastFullResult},
    };
}

MaintenanceInfo MaintenanceInfo::fromJson(const QJsonObject &obj) {
    MaintenanceInfo m;
    m.owner = obj.value("owner").toString();
    m.quickEnabled = obj.value("quickEnabled").toBool();
    m.quickIntervalSec = obj.value("quickIntervalSec").toInt();
    m.lastQuickRun = fromIso(obj.value("lastQuickRun"));
    m.nextQuickRun = fromIso(obj.value("nextQuickRun"));
    m.fullEnabled = obj.value("fullEnabled").toBool();
    m.fullIntervalSec = obj.value("fullIntervalSec").toInt();
    m.lastFullRun = fromIso(obj.value("lastFullRun"));
    m.nextFullRun = fromIso(obj.value("nextFullRun"));
    m.lastQuickResult = obj.value("lastQuickResult").toString();
    m.lastFullResult = obj.value("lastFullResult").toString();
    return m;
}

QJsonObject EstimateResult::toJson() const {
    return {
        {"sourcePath", sourcePath},
        {"includedFiles", includedFiles},
        {"includedBytes", includedBytes},
        {"excludedFiles", excludedFiles},
        {"excludedBytes", excludedBytes},
        {"excludedDirs", excludedDirs},
        {"errorCount", errorCount},
        {"estimatedUploadTime", estimatedUploadTime},
        {"sampleExcluded", toJsonArray(sampleExcluded)},
        {"rawOutput", rawOutput},
    };
}

EstimateResult EstimateResult::fromJson(const QJsonObject &obj) {
    EstimateResult r;
    r.sourcePath = obj.value("sourcePath").toString();
    r.includedFiles = obj.value("includedFiles").toInteger();
    r.includedBytes = obj.value("includedBytes").toInteger();
    r.excludedFiles = obj.value("excludedFiles").toInteger();
    r.excludedBytes = obj.value("excludedBytes").toInteger();
    r.excludedDirs = obj.value("excludedDirs").toInteger();
    r.errorCount = obj.value("errorCount").toInteger();
    r.estimatedUploadTime = obj.value("estimatedUploadTime").toString();
    r.sampleExcluded = fromJsonStringList(obj.value("sampleExcluded"));
    r.rawOutput = obj.value("rawOutput").toString();
    return r;
}

QJsonObject DiffResult::toJson() const {
    return {
        {"snapshotA", snapshotA},
        {"snapshotB", snapshotB},
        {"filesAdded", filesAdded},
        {"filesRemoved", filesRemoved},
        {"filesModified", filesModified},
        {"dirsAdded", dirsAdded},
        {"dirsRemoved", dirsRemoved},
        {"lines", toJsonArray(lines)},
    };
}

DiffResult DiffResult::fromJson(const QJsonObject &obj) {
    DiffResult d;
    d.snapshotA = obj.value("snapshotA").toString();
    d.snapshotB = obj.value("snapshotB").toString();
    d.filesAdded = obj.value("filesAdded").toInteger();
    d.filesRemoved = obj.value("filesRemoved").toInteger();
    d.filesModified = obj.value("filesModified").toInteger();
    d.dirsAdded = obj.value("dirsAdded").toInteger();
    d.dirsRemoved = obj.value("dirsRemoved").toInteger();
    d.lines = fromJsonStringList(obj.value("lines"));
    return d;
}

QJsonObject RestoreOptions::toJson() const {
    return {
        {"objectId", objectId},
        {"sourcePath", sourcePath},
        {"subpath", subpath},
        {"destinationPath", destinationPath},
        {"inPlace", inPlace},
        {"overwriteExisting", overwriteExisting},
        {"overwriteConfirmed", overwriteConfirmed},
        {"skipExisting", skipExisting},
        {"writeAtomically", writeAtomically},
        {"writeSparseFiles", writeSparseFiles},
        {"restoreOwners", restoreOwners},
        {"restorePermissions", restorePermissions},
        {"restoreTimes", restoreTimes},
        {"ignorePermissionErrors", ignorePermissionErrors},
        {"parallel", parallel},
        {"estimatedBytes", estimatedBytes},
        {"itemCount", itemCount},
    };
}

RestoreOptions RestoreOptions::fromJson(const QJsonObject &obj) {
    RestoreOptions o;
    o.objectId = obj.value("objectId").toString();
    o.sourcePath = obj.value("sourcePath").toString();
    o.subpath = obj.value("subpath").toString();
    o.destinationPath = obj.value("destinationPath").toString();
    o.inPlace = obj.value("inPlace").toBool();
    o.overwriteExisting = obj.value("overwriteExisting").toBool();
    o.overwriteConfirmed = obj.value("overwriteConfirmed").toBool();
    o.skipExisting = obj.value("skipExisting").toBool(true);
    o.writeAtomically = obj.value("writeAtomically").toBool(true);
    o.writeSparseFiles = obj.value("writeSparseFiles").toBool();
    o.restoreOwners = obj.value("restoreOwners").toBool();
    o.restorePermissions = obj.value("restorePermissions").toBool(true);
    o.restoreTimes = obj.value("restoreTimes").toBool(true);
    o.ignorePermissionErrors = obj.value("ignorePermissionErrors").toBool();
    o.parallel = obj.value("parallel").toInt(8);
    o.estimatedBytes = obj.value("estimatedBytes").toInteger();
    o.itemCount = obj.value("itemCount").toInt();
    return o;
}

QJsonObject RestorePlan::toJson() const {
    return {
        {"allowed", allowed},
        {"blockingErrors", toJsonArray(blockingErrors)},
        {"warnings", toJsonArray(warnings)},
        {"resolvedDestination", resolvedDestination},
        {"requiredBytes", requiredBytes},
        {"availableBytes", availableBytes},
        {"needsRootForOwners", needsRootForOwners},
        {"normalizeOwnershipToUser", normalizeOwnershipToUser},
        {"kopiaArgs", toJsonArray(kopiaArgs)},
    };
}

RestorePlan RestorePlan::fromJson(const QJsonObject &obj) {
    RestorePlan p;
    p.allowed = obj.value("allowed").toBool();
    p.blockingErrors = fromJsonStringList(obj.value("blockingErrors"));
    p.warnings = fromJsonStringList(obj.value("warnings"));
    p.resolvedDestination = obj.value("resolvedDestination").toString();
    p.requiredBytes = obj.value("requiredBytes").toInteger();
    p.availableBytes = obj.value("availableBytes").toInteger();
    p.needsRootForOwners = obj.value("needsRootForOwners").toBool();
    p.normalizeOwnershipToUser = obj.value("normalizeOwnershipToUser").toBool();
    p.kopiaArgs = fromJsonStringList(obj.value("kopiaArgs"));
    return p;
}

QJsonObject BackupRun::toJson() const {
    return {
        {"id", id},
        {"startTime", toIso(startTime)},
        {"endTime", toIso(endTime)},
        {"durationSec", durationSec},
        {"trigger", trigger},
        {"outcome", outcome},
        {"summary", summary},
        {"bytesUploaded", bytesUploaded},
        {"filesProcessed", filesProcessed},
        {"errorCount", errorCount},
        {"logText", logText},
    };
}

BackupRun BackupRun::fromJson(const QJsonObject &obj) {
    BackupRun r;
    r.id = obj.value("id").toString();
    r.startTime = fromIso(obj.value("startTime"));
    r.endTime = fromIso(obj.value("endTime"));
    r.durationSec = obj.value("durationSec").toInteger();
    r.trigger = obj.value("trigger").toString();
    r.outcome = obj.value("outcome").toString();
    r.summary = obj.value("summary").toString();
    r.bytesUploaded = obj.value("bytesUploaded").toInteger();
    r.filesProcessed = obj.value("filesProcessed").toInt();
    r.errorCount = obj.value("errorCount").toInt();
    r.logText = obj.value("logText").toString();
    return r;
}

QString diagnosticCategoryToString(DiagnosticCategory cat) {
    switch (cat) {
    case DiagnosticCategory::None:
        return QStringLiteral("none");
    case DiagnosticCategory::MissingNasSubpath:
        return QStringLiteral("missing_nas_subpath");
    case DiagnosticCategory::NetworkUnreachable:
        return QStringLiteral("network_unreachable");
    case DiagnosticCategory::RepoLocked:
        return QStringLiteral("repo_locked");
    case DiagnosticCategory::PermissionDenied:
        return QStringLiteral("permission_denied");
    case DiagnosticCategory::DiskFull:
        return QStringLiteral("disk_full");
    case DiagnosticCategory::ConfigInvalid:
        return QStringLiteral("config_invalid");
    case DiagnosticCategory::Unknown:
        return QStringLiteral("unknown");
    }
    return QStringLiteral("unknown");
}

DiagnosticCategory diagnosticCategoryFromString(const QString &str) {
    if (str == QStringLiteral("none"))
        return DiagnosticCategory::None;
    if (str == QStringLiteral("missing_nas_subpath"))
        return DiagnosticCategory::MissingNasSubpath;
    if (str == QStringLiteral("network_unreachable"))
        return DiagnosticCategory::NetworkUnreachable;
    if (str == QStringLiteral("repo_locked"))
        return DiagnosticCategory::RepoLocked;
    if (str == QStringLiteral("permission_denied"))
        return DiagnosticCategory::PermissionDenied;
    if (str == QStringLiteral("disk_full"))
        return DiagnosticCategory::DiskFull;
    if (str == QStringLiteral("config_invalid"))
        return DiagnosticCategory::ConfigInvalid;
    return DiagnosticCategory::Unknown;
}

QJsonObject DiagnosticIssue::toJson() const {
    return {
        {"category", diagnosticCategoryToString(category)},
        {"severity", severity},
        {"title", title},
        {"summary", summary},
        {"offendingPath", offendingPath},
        {"remediation", remediation},
        {"timestamp", toIso(timestamp)},
    };
}

DiagnosticIssue DiagnosticIssue::fromJson(const QJsonObject &obj) {
    DiagnosticIssue d;
    d.category = diagnosticCategoryFromString(obj.value("category").toString());
    d.severity = obj.value("severity").toString();
    d.title = obj.value("title").toString();
    d.summary = obj.value("summary").toString();
    d.offendingPath = obj.value("offendingPath").toString();
    d.remediation = obj.value("remediation").toString();
    d.timestamp = fromIso(obj.value("timestamp"));
    return d;
}

QJsonObject JobProgress::toJson() const {
    return {
        {"jobId", jobId},
        {"kind", kind},
        {"state", state},
        {"percent", percent},
        {"bytesProcessed", bytesProcessed},
        {"totalBytes", totalBytes},
        {"filesProcessed", filesProcessed},
        {"bytesPerSec", bytesPerSec},
        {"currentPath", currentPath},
        {"message", message},
        {"startedAt", toIso(startedAt)},
    };
}

JobProgress JobProgress::fromJson(const QJsonObject &obj) {
    JobProgress p;
    p.jobId = obj.value("jobId").toString();
    p.kind = obj.value("kind").toString();
    p.state = obj.value("state").toString();
    p.percent = obj.value("percent").toDouble(-1.0);
    p.bytesProcessed = obj.value("bytesProcessed").toInteger();
    p.totalBytes = obj.value("totalBytes").toInteger();
    p.filesProcessed = obj.value("filesProcessed").toInteger();
    p.bytesPerSec = obj.value("bytesPerSec").toInteger();
    p.currentPath = obj.value("currentPath").toString();
    p.message = obj.value("message").toString();
    p.startedAt = fromIso(obj.value("startedAt"));
    return p;
}

} // namespace kairn
