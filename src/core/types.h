#pragma once

// Frozen shared domain types for Kairn (used across kairn_engine, kairn-helper, and kairn_ui).
// Keep strictly Qt6::Core-only so kairn-helper never links GUI/QML libraries.

#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace kairn {

enum class ProfileMode {
    System,
    User,
};

QString profileModeToString(ProfileMode mode);
ProfileMode profileModeFromString(const QString &str);

struct Profile {
    QString id;
    QString name;
    ProfileMode mode = ProfileMode::User;
    QString configPath;
    QString serviceName;
    QString timerName;
    QString wrapperScriptPath;
    QString failureLogPath;
    QStringList managedSources;
    bool autoDiscovered = false;
    bool readOnlyWrapper = false;

    QJsonObject toJson() const;
    static Profile fromJson(const QJsonObject &obj);
};

struct RepoStatus {
    bool connected = false;
    QString configFile;
    QString storageType;
    QString storageDescription;
    QString hostname;
    QString username;
    QString hashAlgorithm;
    QString encryptionAlgorithm;
    QString splitter;
    QString formatVersion;
    bool readOnly = false;
    QString error;

    QJsonObject toJson() const;
    static RepoStatus fromJson(const QJsonObject &obj);
};

struct SystemdStatus {
    bool available = false;
    QString serviceName;
    QString serviceActiveState;
    QString serviceSubState;
    QString serviceResult;
    QDateTime lastTriggerTime;
    QDateTime lastFinishTime;
    qint64 lastDurationSec = 0;
    QString timerName;
    bool timerEnabled = false;
    bool timerPaused = false;
    QString timerActiveState;
    QString onCalendar;
    QString randomizedDelay;
    bool persistent = false;
    QDateTime nextRunTime;
    QStringList nextRunPreviews;
    int niceLevel = 0;
    QString ioSchedulingClass;

    QJsonObject toJson() const;
    static SystemdStatus fromJson(const QJsonObject &obj);
};

enum class MountState {
    Mounted,
    OfflineSafely,
    PathMissing,
    Unknown,
};

QString mountStateToString(MountState state);
MountState mountStateFromString(const QString &str);

struct MountHealth {
    QString mountPoint;
    QString host;
    int port = 2049;
    QString expectedSource;
    QString fsType;
    MountState state = MountState::Unknown;
    bool hostReachable = false;
    bool mounted = false;
    QStringList missingPaths;
    QString detail;

    QJsonObject toJson() const;
    static MountHealth fromJson(const QJsonObject &obj);
};

struct SourceEntry {
    QString path;
    QString userName;
    QString hostName;
    bool isNetworkOrRemovable = false;
    bool skipWhenOffline = false;
    QString mountPoint;
    MountState healthState = MountState::Mounted;
    bool existsLocally = true;
    int snapshotCount = 0;
    qint64 latestSizeBytes = 0;
    QDateTime latestSnapshotTime;
    QString latestSnapshotId;

    QJsonObject toJson() const;
    static SourceEntry fromJson(const QJsonObject &obj);
};

struct WrapperConfig {
    QString filePath;
    bool valid = false;
    bool editable = false;
    QString parseError;
    QString configPath;
    QString synologyHost;
    QString synologyMount;
    QString synologySource;
    QStringList localPaths;
    QStringList synologyPaths;

    QJsonObject toJson() const;
    static WrapperConfig fromJson(const QJsonObject &obj);
};

struct SnapshotInfo {
    QString id;
    QString rootObjectId;
    QString sourcePath;
    QString sourceUser;
    QString sourceHost;
    QDateTime startTime;
    QDateTime endTime;
    qint64 durationSec = 0;
    qint64 totalSizeBytes = 0;
    qint64 totalFileCount = 0;
    qint64 totalDirCount = 0;
    qint64 newDataBytes = 0;
    qint64 cachedFiles = 0;
    qint64 hashedFiles = 0;
    qint64 errorCount = 0;
    bool incomplete = false;
    bool isLatest = false;
    QStringList pins;
    QStringList retentionReasons;
    QVariantMap tags;
    QString description;

    QJsonObject toJson() const;
    static SnapshotInfo fromJson(const QJsonObject &obj);
};

struct DirEntry {
    QString name;
    QString fullPath;
    QString objectId;
    QString type; // "file", "dir", "symlink"
    qint64 sizeBytes = 0;
    QDateTime modTime;
    QString permissions;
    int uid = 0;
    int gid = 0;
    QString symlinkTarget;

    bool isDir() const { return type == QStringLiteral("dir"); }
    bool isSymlink() const { return type == QStringLiteral("symlink"); }

    QJsonObject toJson() const;
    static DirEntry fromJson(const QJsonObject &obj);
};

struct FileVersion {
    QString snapshotId;
    QString rootObjectId;
    QString objectId;
    QDateTime snapshotTime;
    QDateTime modTime;
    qint64 sizeBytes = 0;
    bool changedFromPrevious = false;
    QStringList pins;

    QJsonObject toJson() const;
    static FileVersion fromJson(const QJsonObject &obj);
};

struct SourceFootprint {
    QString sourcePath;
    qint64 logicalBytes = 0;
    qint64 storedBytes = 0;
    int snapshotCount = 0;

    QJsonObject toJson() const;
    static SourceFootprint fromJson(const QJsonObject &obj);
};

struct StorageTrendPoint {
    QDateTime timestamp;
    qint64 logicalBytes = 0;
    qint64 storedBytes = 0;
    qint64 newBytes = 0;

    QJsonObject toJson() const;
    static StorageTrendPoint fromJson(const QJsonObject &obj);
};

struct StorageStats {
    qint64 logicalBytes = 0;
    qint64 uniqueLogicalBytes = 0;
    qint64 packedBytes = 0;
    qint64 storedBlobBytes = 0;
    qint64 contentCount = 0;
    qint64 blobCount = 0;
    double savingsPercent = 0.0;
    double dedupRatio = 1.0;
    double compressionRatio = 1.0;
    QList<SourceFootprint> perSource;
    QList<StorageTrendPoint> trend;

    QJsonObject toJson() const;
    static StorageStats fromJson(const QJsonObject &obj);
};

struct PolicyConfig {
    QString target = QStringLiteral("global");
    bool isGlobal = true;

    int keepLatest = 10;
    bool keepLatestOverridden = false;
    int keepHourly = 48;
    bool keepHourlyOverridden = false;
    int keepDaily = 7;
    bool keepDailyOverridden = false;
    int keepWeekly = 4;
    bool keepWeeklyOverridden = false;
    int keepMonthly = 24;
    bool keepMonthlyOverridden = false;
    int keepAnnual = 3;
    bool keepAnnualOverridden = false;

    QStringList ignoreRules;
    bool ignoreRulesOverridden = false;
    QStringList dotIgnoreFiles;
    bool dotIgnoreFilesOverridden = false;
    bool noParentIgnoreRules = false;
    bool ignoreCacheDirs = true;
    bool ignoreCacheDirsOverridden = false;

    QString compressor;
    bool compressorOverridden = false;

    int intervalSeconds = 0;
    bool intervalOverridden = false;
    QStringList timesOfDay;
    bool timesOfDayOverridden = false;

    QJsonObject rawEffective;
    QJsonObject rawDefined;

    QJsonObject toJson() const;
    static PolicyConfig fromJson(const QJsonObject &obj);
};

struct MaintenanceInfo {
    QString owner;
    bool quickEnabled = false;
    int quickIntervalSec = 0;
    QDateTime lastQuickRun;
    QDateTime nextQuickRun;
    bool fullEnabled = false;
    int fullIntervalSec = 0;
    QDateTime lastFullRun;
    QDateTime nextFullRun;
    QString lastQuickResult;
    QString lastFullResult;

    QJsonObject toJson() const;
    static MaintenanceInfo fromJson(const QJsonObject &obj);
};

struct EstimateResult {
    QString sourcePath;
    qint64 includedFiles = 0;
    qint64 includedBytes = 0;
    qint64 excludedFiles = 0;
    qint64 excludedBytes = 0;
    qint64 excludedDirs = 0;
    qint64 errorCount = 0;
    QString estimatedUploadTime;
    QStringList sampleExcluded;
    QString rawOutput;

    QJsonObject toJson() const;
    static EstimateResult fromJson(const QJsonObject &obj);
};

struct DiffResult {
    QString snapshotA;
    QString snapshotB;
    qint64 filesAdded = 0;
    qint64 filesRemoved = 0;
    qint64 filesModified = 0;
    qint64 dirsAdded = 0;
    qint64 dirsRemoved = 0;
    QStringList lines;

    QJsonObject toJson() const;
    static DiffResult fromJson(const QJsonObject &obj);
};

struct RestoreOptions {
    QString objectId;
    QString sourcePath;
    QString subpath;
    QString destinationPath;
    bool inPlace = false;
    bool overwriteExisting = false;
    bool overwriteConfirmed = false;
    bool skipExisting = true;
    bool writeAtomically = true;
    bool writeSparseFiles = false;
    bool restoreOwners = false;
    bool restorePermissions = true;
    bool restoreTimes = true;
    bool ignorePermissionErrors = false;
    int parallel = 8;
    qint64 estimatedBytes = 0;
    int itemCount = 0;

    QJsonObject toJson() const;
    static RestoreOptions fromJson(const QJsonObject &obj);
};

struct RestorePlan {
    bool allowed = false;
    QStringList blockingErrors;
    QStringList warnings;
    QString resolvedDestination;
    qint64 requiredBytes = 0;
    qint64 availableBytes = 0;
    bool needsRootForOwners = false;
    bool normalizeOwnershipToUser = false;
    QStringList kopiaArgs;

    QJsonObject toJson() const;
    static RestorePlan fromJson(const QJsonObject &obj);
};

struct BackupRun {
    QString id;
    QDateTime startTime;
    QDateTime endTime;
    qint64 durationSec = 0;
    QString trigger; // "scheduled", "manual"
    QString outcome; // "success", "success_nas_offline", "warning", "failed", "running", "cancelled"
    QString summary;
    qint64 bytesUploaded = 0;
    int filesProcessed = 0;
    int errorCount = 0;
    QString logText;

    QJsonObject toJson() const;
    static BackupRun fromJson(const QJsonObject &obj);
};

enum class DiagnosticCategory {
    None,
    MissingNasSubpath,
    NetworkUnreachable,
    RepoLocked,
    PermissionDenied,
    DiskFull,
    ConfigInvalid,
    Unknown,
};

QString diagnosticCategoryToString(DiagnosticCategory cat);
DiagnosticCategory diagnosticCategoryFromString(const QString &str);

struct DiagnosticIssue {
    DiagnosticCategory category = DiagnosticCategory::None;
    QString severity; // "info", "warning", "error"
    QString title;
    QString summary;
    QString offendingPath;
    QString remediation;
    QDateTime timestamp;

    QJsonObject toJson() const;
    static DiagnosticIssue fromJson(const QJsonObject &obj);
};

struct JobProgress {
    QString jobId;
    QString kind;  // "backup", "restore", "verify", "maintenance", "estimate", "mount"
    QString state; // "idle", "running", "completed", "failed", "cancelled"
    double percent = -1.0;
    qint64 bytesProcessed = 0;
    qint64 totalBytes = 0;
    qint64 filesProcessed = 0;
    qint64 bytesPerSec = 0;
    QString currentPath;
    QString message;
    QDateTime startedAt;

    QJsonObject toJson() const;
    static JobProgress fromJson(const QJsonObject &obj);
};

} // namespace kairn
