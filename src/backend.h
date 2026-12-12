#pragma once

// Main QObject facade exposed to QML as `backend`.
// Drives Tier 1 unprivileged startup (systemd, wrapper config, 3-state NAS
// mount health, journald runs & diagnostics), Tier 2 unlocked repo ops over
// IBrokerClient, xdg-desktop-portal file picking via IFilePicker, and full
// deterministic --demo mode for visual verification and offscreen UI tests.

#include "broker_client.h"
#include "core/mount_monitor.h"
#include "core/profile_store.h"
#include "core/systemd_client.h"
#include "core/types.h"
#include "filepicker.h"
#include "models.h"

#include <QEventLoopLocker>
#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <memory>

class Backend : public QObject {
    Q_OBJECT

    // Startup / demo / navigation hints
    Q_PROPERTY(bool demoMode READ demoMode CONSTANT)
    Q_PROPERTY(QString demoState READ demoState WRITE setDemoState NOTIFY stateChanged)
    Q_PROPERTY(int initialPage READ initialPage CONSTANT)
    Q_PROPERTY(int initialSubTab READ initialSubTab CONSTANT)
    Q_PROPERTY(QString initialDialog READ initialDialog CONSTANT)

    // Profile & lock/privilege state
    Q_PROPERTY(QString activeProfileId READ activeProfileId NOTIFY profileChanged)
    Q_PROPERTY(QString activeProfileName READ activeProfileName NOTIFY profileChanged)
    Q_PROPERTY(QString activeProfileMode READ activeProfileMode NOTIFY profileChanged)
    Q_PROPERTY(QString activeProfileConfig READ activeProfileConfig NOTIFY profileChanged)
    Q_PROPERTY(bool isSystemProfile READ isSystemProfile NOTIFY profileChanged)
    Q_PROPERTY(bool hasProfiles READ hasProfiles NOTIFY profileChanged)
    Q_PROPERTY(bool unlocked READ unlocked NOTIFY unlockedChanged)
    Q_PROPERTY(bool unlocking READ unlocking NOTIFY unlockedChanged)
    Q_PROPERTY(bool refreshing READ refreshing NOTIFY stateChanged)
    Q_PROPERTY(QString brokerError READ brokerError NOTIFY stateChanged)

    // Screen 1: Overview Hero & KPIs
    Q_PROPERTY(QString heroState READ heroState NOTIFY stateChanged)
    Q_PROPERTY(QString statusHeadline READ statusHeadline NOTIFY stateChanged)
    Q_PROPERTY(QString statusSubline READ statusSubline NOTIFY stateChanged)
    Q_PROPERTY(QString repoTargetLabel READ repoTargetLabel NOTIFY stateChanged)
    Q_PROPERTY(QString lastDurationText READ lastDurationText NOTIFY stateChanged)
    Q_PROPERTY(QString nextRunText READ nextRunText NOTIFY stateChanged)
    Q_PROPERTY(bool schedulePaused READ schedulePaused NOTIFY stateChanged)
    Q_PROPERTY(int snapshotCount READ snapshotCount NOTIFY snapshotsChanged)
    Q_PROPERTY(int pinnedCount READ pinnedCount NOTIFY snapshotsChanged)
    Q_PROPERTY(QString latestSnapshotText READ latestSnapshotText NOTIFY snapshotsChanged)
    Q_PROPERTY(QString storedFootprintText READ storedFootprintText NOTIFY statsChanged)
    Q_PROPERTY(QString logicalFootprintText READ logicalFootprintText NOTIFY statsChanged)
    Q_PROPERTY(QString savingsPercentText READ savingsPercentText NOTIFY statsChanged)
    Q_PROPERTY(QString dedupRatioText READ dedupRatioText NOTIFY statsChanged)
    Q_PROPERTY(QString compressionRatioText READ compressionRatioText NOTIFY statsChanged)
    Q_PROPERTY(double dedupBarFraction READ dedupBarFraction NOTIFY statsChanged)
    Q_PROPERTY(double compressionBarFraction READ compressionBarFraction NOTIFY statsChanged)
    Q_PROPERTY(QString scheduleStatusText READ scheduleStatusText NOTIFY stateChanged)
    Q_PROPERTY(QString maintenanceStatusText READ maintenanceStatusText NOTIFY statsChanged)

    // 3-state NAS / Network mount health
    Q_PROPERTY(bool hasNetworkMount READ hasNetworkMount NOTIFY sourcesChanged)
    Q_PROPERTY(QString nasHostLabel READ nasHostLabel NOTIFY sourcesChanged)
    Q_PROPERTY(QString nasMountPoint READ nasMountPoint NOTIFY sourcesChanged)
    Q_PROPERTY(QString nasMountState READ nasMountState NOTIFY sourcesChanged)
    Q_PROPERTY(QString nasMountDetail READ nasMountDetail NOTIFY sourcesChanged)
    Q_PROPERTY(QStringList nasMissingPaths READ nasMissingPaths NOTIFY sourcesChanged)

    // Models
    Q_PROPERTY(QObject *profileModel READ profileModel CONSTANT)
    Q_PROPERTY(QObject *localSourceModel READ localSourceModel CONSTANT)
    Q_PROPERTY(QObject *networkSourceModel READ networkSourceModel CONSTANT)
    Q_PROPERTY(QObject *recentRunModel READ recentRunModel CONSTANT)
    Q_PROPERTY(QObject *backupRunModel READ backupRunModel CONSTANT)
    Q_PROPERTY(QObject *logLineModel READ logLineModel CONSTANT)
    Q_PROPERTY(QObject *snapshotModel READ snapshotModel CONSTANT)
    Q_PROPERTY(QObject *dirEntryModel READ dirEntryModel CONSTANT)
    Q_PROPERTY(QObject *fileVersionModel READ fileVersionModel CONSTANT)

    // Screen 2: Snapshots & Restore Browser
    Q_PROPERTY(QStringList snapshotSources READ snapshotSources NOTIFY snapshotsChanged)
    Q_PROPERTY(QString selectedSourceFilter READ selectedSourceFilter WRITE setSelectedSourceFilter NOTIFY snapshotsChanged)
    Q_PROPERTY(QString selectedSnapshotId READ selectedSnapshotId NOTIFY snapshotsChanged)
    Q_PROPERTY(QString selectedSnapshotSource READ selectedSnapshotSource NOTIFY snapshotsChanged)
    Q_PROPERTY(QString selectedSnapshotTimeText READ selectedSnapshotTimeText NOTIFY snapshotsChanged)
    Q_PROPERTY(bool selectedSnapshotPinned READ selectedSnapshotPinned NOTIFY snapshotsChanged)
    Q_PROPERTY(QString currentBrowsePath READ currentBrowsePath NOTIFY browserChanged)
    Q_PROPERTY(QVariantList breadcrumbs READ breadcrumbs NOTIFY browserChanged)
    Q_PROPERTY(QString browseFilter READ browseFilter WRITE setBrowseFilter NOTIFY browserChanged)
    Q_PROPERTY(bool versionDrawerOpen READ versionDrawerOpen WRITE setVersionDrawerOpen NOTIFY browserChanged)
    Q_PROPERTY(QString versionTargetPath READ versionTargetPath NOTIFY browserChanged)
    Q_PROPERTY(bool previewOpen READ previewOpen WRITE setPreviewOpen NOTIFY browserChanged)
    Q_PROPERTY(bool previewLoading READ previewLoading NOTIFY browserChanged)
    Q_PROPERTY(QString previewTitle READ previewTitle NOTIFY browserChanged)
    Q_PROPERTY(QString previewContent READ previewContent NOTIFY browserChanged)
    Q_PROPERTY(bool previewIsImage READ previewIsImage NOTIFY browserChanged)
    Q_PROPERTY(bool previewIsBinary READ previewIsBinary NOTIFY browserChanged)
    Q_PROPERTY(bool previewTooLarge READ previewTooLarge NOTIFY browserChanged)
    Q_PROPERTY(bool previewTruncated READ previewTruncated NOTIFY browserChanged)
    Q_PROPERTY(QString previewDataUri READ previewDataUri NOTIFY browserChanged)
    Q_PROPERTY(QString previewMimeType READ previewMimeType NOTIFY browserChanged)
    Q_PROPERTY(qint64 previewSizeBytes READ previewSizeBytes NOTIFY browserChanged)
    Q_PROPERTY(QString previewSizeText READ previewSizeText NOTIFY browserChanged)
    Q_PROPERTY(QString previewObjectId READ previewObjectId NOTIFY browserChanged)
    Q_PROPERTY(QString previewError READ previewError NOTIFY browserChanged)
    Q_PROPERTY(QString activeMountPoint READ activeMountPoint NOTIFY browserChanged)
    Q_PROPERTY(QString diffTitle READ diffTitle NOTIFY browserChanged)
    Q_PROPERTY(QString diffSummary READ diffSummary NOTIFY browserChanged)
    Q_PROPERTY(QStringList diffLines READ diffLines NOTIFY browserChanged)

    // Safe Restore Wizard
    Q_PROPERTY(QString restoreSourceLabel READ restoreSourceLabel NOTIFY restorePlanChanged)
    Q_PROPERTY(QString restoreSubpath READ restoreSubpath NOTIFY restorePlanChanged)
    Q_PROPERTY(QString restoreDestination READ restoreDestination WRITE setRestoreDestination NOTIFY restorePlanChanged)
    Q_PROPERTY(bool restoreInPlace READ restoreInPlace WRITE setRestoreInPlace NOTIFY restorePlanChanged)
    Q_PROPERTY(bool restoreOverwrite READ restoreOverwrite WRITE setRestoreOverwrite NOTIFY restorePlanChanged)
    Q_PROPERTY(bool restoreOverwriteConfirmed READ restoreOverwriteConfirmed WRITE setRestoreOverwriteConfirmed NOTIFY restorePlanChanged)
    Q_PROPERTY(bool restoreSkipExisting READ restoreSkipExisting WRITE setRestoreSkipExisting NOTIFY restorePlanChanged)
    Q_PROPERTY(bool restoreWriteAtomically READ restoreWriteAtomically WRITE setRestoreWriteAtomically NOTIFY restorePlanChanged)
    Q_PROPERTY(bool restoreSparseFiles READ restoreSparseFiles WRITE setRestoreSparseFiles NOTIFY restorePlanChanged)
    Q_PROPERTY(bool restoreOwners READ restoreOwners WRITE setRestoreOwners NOTIFY restorePlanChanged)
    Q_PROPERTY(bool restorePermissions READ restorePermissions WRITE setRestorePermissions NOTIFY restorePlanChanged)
    Q_PROPERTY(bool restoreTimes READ restoreTimes WRITE setRestoreTimes NOTIFY restorePlanChanged)
    Q_PROPERTY(bool restoreIgnorePermErrors READ restoreIgnorePermErrors WRITE setRestoreIgnorePermErrors NOTIFY restorePlanChanged)
    Q_PROPERTY(int restoreParallel READ restoreParallel WRITE setRestoreParallel NOTIFY restorePlanChanged)
    Q_PROPERTY(int restoreItemCount READ restoreItemCount NOTIFY restorePlanChanged)
    Q_PROPERTY(QString restoreEstimatedSizeText READ restoreEstimatedSizeText NOTIFY restorePlanChanged)
    Q_PROPERTY(QString restoreAvailableSpaceText READ restoreAvailableSpaceText NOTIFY restorePlanChanged)
    Q_PROPERTY(bool restoreSpaceSufficient READ restoreSpaceSufficient NOTIFY restorePlanChanged)
    Q_PROPERTY(bool restoreAllowed READ restoreAllowed NOTIFY restorePlanChanged)
    Q_PROPERTY(QStringList restoreBlockingErrors READ restoreBlockingErrors NOTIFY restorePlanChanged)
    Q_PROPERTY(QStringList restoreWarnings READ restoreWarnings NOTIFY restorePlanChanged)
    Q_PROPERTY(bool restoreNeedsRootForOwners READ restoreNeedsRootForOwners NOTIFY restorePlanChanged)
    Q_PROPERTY(bool restoreCompleted READ restoreCompleted NOTIFY restorePlanChanged)
    Q_PROPERTY(QString restoreResultSummary READ restoreResultSummary NOTIFY restorePlanChanged)
    Q_PROPERTY(QString restoreCompletedPath READ restoreCompletedPath NOTIFY restorePlanChanged)

    // Screen 3: Sources & Schedule
    Q_PROPERTY(bool wrapperEditable READ wrapperEditable NOTIFY sourcesChanged)
    Q_PROPERTY(bool hasUnsavedSourceChanges READ hasUnsavedSourceChanges NOTIFY sourcesChanged)
    Q_PROPERTY(QString unsavedChangesSummary READ unsavedChangesSummary NOTIFY sourcesChanged)
    Q_PROPERTY(QString unsavedDiffPreview READ unsavedDiffPreview NOTIFY sourcesChanged)
    Q_PROPERTY(QString scheduleCadence READ scheduleCadence WRITE setScheduleCadence NOTIFY scheduleChanged)
    Q_PROPERTY(QString scheduleTime READ scheduleTime WRITE setScheduleTime NOTIFY scheduleChanged)
    Q_PROPERTY(QString scheduleOnCalendar READ scheduleOnCalendar WRITE setScheduleOnCalendar NOTIFY scheduleChanged)
    Q_PROPERTY(QString scheduleRandomizedDelay READ scheduleRandomizedDelay WRITE setScheduleRandomizedDelay NOTIFY scheduleChanged)
    Q_PROPERTY(bool schedulePersistent READ schedulePersistent WRITE setSchedulePersistent NOTIFY scheduleChanged)
    Q_PROPERTY(QString scheduleNiceLabel READ scheduleNiceLabel NOTIFY scheduleChanged)
    Q_PROPERTY(QStringList scheduleNextRuns READ scheduleNextRuns NOTIFY scheduleChanged)
    Q_PROPERTY(bool scheduleHasChanges READ scheduleHasChanges NOTIFY scheduleChanged)
    Q_PROPERTY(QString scheduleValidationError READ scheduleValidationError NOTIFY scheduleChanged)

    // Dry-run Estimate Dialog
    Q_PROPERTY(bool estimating READ estimating NOTIFY estimateChanged)
    Q_PROPERTY(QString estimatePath READ estimatePath NOTIFY estimateChanged)
    Q_PROPERTY(bool estimateIsPendingAdd READ estimateIsPendingAdd NOTIFY estimateChanged)
    Q_PROPERTY(bool estimateIsNetwork READ estimateIsNetwork NOTIFY estimateChanged)
    Q_PROPERTY(bool estimateSkipOffline READ estimateSkipOffline WRITE setEstimateSkipOffline NOTIFY estimateChanged)
    Q_PROPERTY(qint64 estimateIncludedFiles READ estimateIncludedFiles NOTIFY estimateChanged)
    Q_PROPERTY(QString estimateIncludedSizeText READ estimateIncludedSizeText NOTIFY estimateChanged)
    Q_PROPERTY(qint64 estimateExcludedFiles READ estimateExcludedFiles NOTIFY estimateChanged)
    Q_PROPERTY(QString estimateExcludedSizeText READ estimateExcludedSizeText NOTIFY estimateChanged)
    Q_PROPERTY(QString estimateUploadTime READ estimateUploadTime NOTIFY estimateChanged)
    Q_PROPERTY(QStringList estimateSampleExcluded READ estimateSampleExcluded NOTIFY estimateChanged)

    // Screen 4: Policies & Storage
    Q_PROPERTY(QStringList policyTargets READ policyTargets NOTIFY policyChanged)
    Q_PROPERTY(QString selectedPolicyTarget READ selectedPolicyTarget WRITE setSelectedPolicyTarget NOTIFY policyChanged)
    Q_PROPERTY(bool policyIsGlobal READ policyIsGlobal NOTIFY policyChanged)
    Q_PROPERTY(int keepLatest READ keepLatest WRITE setKeepLatest NOTIFY policyChanged)
    Q_PROPERTY(bool keepLatestOverridden READ keepLatestOverridden NOTIFY policyChanged)
    Q_PROPERTY(int keepHourly READ keepHourly WRITE setKeepHourly NOTIFY policyChanged)
    Q_PROPERTY(bool keepHourlyOverridden READ keepHourlyOverridden NOTIFY policyChanged)
    Q_PROPERTY(int keepDaily READ keepDaily WRITE setKeepDaily NOTIFY policyChanged)
    Q_PROPERTY(bool keepDailyOverridden READ keepDailyOverridden NOTIFY policyChanged)
    Q_PROPERTY(int keepWeekly READ keepWeekly WRITE setKeepWeekly NOTIFY policyChanged)
    Q_PROPERTY(bool keepWeeklyOverridden READ keepWeeklyOverridden NOTIFY policyChanged)
    Q_PROPERTY(int keepMonthly READ keepMonthly WRITE setKeepMonthly NOTIFY policyChanged)
    Q_PROPERTY(bool keepMonthlyOverridden READ keepMonthlyOverridden NOTIFY policyChanged)
    Q_PROPERTY(int keepAnnual READ keepAnnual WRITE setKeepAnnual NOTIFY policyChanged)
    Q_PROPERTY(bool keepAnnualOverridden READ keepAnnualOverridden NOTIFY policyChanged)
    Q_PROPERTY(QString retentionSummary READ retentionSummary NOTIFY policyChanged)
    Q_PROPERTY(bool retentionPruneRisk READ retentionPruneRisk NOTIFY policyChanged)
    Q_PROPERTY(QStringList ignoreRules READ ignoreRules NOTIFY policyChanged)
    Q_PROPERTY(bool ignoreRulesOverridden READ ignoreRulesOverridden NOTIFY policyChanged)
    Q_PROPERTY(QStringList dotIgnoreFiles READ dotIgnoreFiles NOTIFY policyChanged)
    Q_PROPERTY(bool ignoreCacheDirs READ ignoreCacheDirs WRITE setIgnoreCacheDirs NOTIFY policyChanged)
    Q_PROPERTY(bool ignoreCacheDirsOverridden READ ignoreCacheDirsOverridden NOTIFY policyChanged)
    Q_PROPERTY(bool policyHasChanges READ policyHasChanges NOTIFY policyChanged)

    // Storage Analytics & Maintenance
    Q_PROPERTY(QVariantList funnelSeries READ funnelSeries NOTIFY statsChanged)
    Q_PROPERTY(QVariantList sourceFootprintSeries READ sourceFootprintSeries NOTIFY statsChanged)
    Q_PROPERTY(QVariantList trendSeries READ trendSeries NOTIFY statsChanged)
    Q_PROPERTY(QString repoStorageType READ repoStorageType NOTIFY statsChanged)
    Q_PROPERTY(QString repoStorageDesc READ repoStorageDesc NOTIFY statsChanged)
    Q_PROPERTY(QString repoEncryption READ repoEncryption NOTIFY statsChanged)
    Q_PROPERTY(QString repoHash READ repoHash NOTIFY statsChanged)
    Q_PROPERTY(QString repoSplitter READ repoSplitter NOTIFY statsChanged)
    Q_PROPERTY(QString repoFormatVersion READ repoFormatVersion NOTIFY statsChanged)
    Q_PROPERTY(QString maintOwner READ maintOwner NOTIFY statsChanged)
    Q_PROPERTY(QString maintQuickSummary READ maintQuickSummary NOTIFY statsChanged)
    Q_PROPERTY(QString maintFullSummary READ maintFullSummary NOTIFY statsChanged)
    Q_PROPERTY(int verifyPercent READ verifyPercent WRITE setVerifyPercent NOTIFY statsChanged)
    Q_PROPERTY(bool isCloudRepo READ isCloudRepo NOTIFY statsChanged)

    // Screen 5: Activity & Diagnostics
    Q_PROPERTY(bool jobActive READ jobActive NOTIFY jobChanged)
    Q_PROPERTY(QString jobKind READ jobKind NOTIFY jobChanged)
    Q_PROPERTY(QString jobTitle READ jobTitle NOTIFY jobChanged)
    Q_PROPERTY(double jobPercent READ jobPercent NOTIFY jobChanged)
    Q_PROPERTY(QString jobProgressText READ jobProgressText NOTIFY jobChanged)
    Q_PROPERTY(QString jobThroughputText READ jobThroughputText NOTIFY jobChanged)
    Q_PROPERTY(QString jobCurrentPath READ jobCurrentPath NOTIFY jobChanged)
    Q_PROPERTY(QString jobMessage READ jobMessage NOTIFY jobChanged)
    Q_PROPERTY(bool hasDiagnosticIssue READ hasDiagnosticIssue NOTIFY diagnosticsChanged)
    Q_PROPERTY(QString diagnosticCategory READ diagnosticCategory NOTIFY diagnosticsChanged)
    Q_PROPERTY(QString diagnosticSeverity READ diagnosticSeverity NOTIFY diagnosticsChanged)
    Q_PROPERTY(QString diagnosticTitle READ diagnosticTitle NOTIFY diagnosticsChanged)
    Q_PROPERTY(QString diagnosticSummary READ diagnosticSummary NOTIFY diagnosticsChanged)
    Q_PROPERTY(QString diagnosticOffendingPath READ diagnosticOffendingPath NOTIFY diagnosticsChanged)
    Q_PROPERTY(QString diagnosticRemediation READ diagnosticRemediation NOTIFY diagnosticsChanged)
    Q_PROPERTY(int selectedRunIndex READ selectedRunIndex WRITE setSelectedRunIndex NOTIFY runsChanged)
    Q_PROPERTY(QString selectedRunTitle READ selectedRunTitle NOTIFY runsChanged)
    Q_PROPERTY(QString selectedRunMeta READ selectedRunMeta NOTIFY runsChanged)
    Q_PROPERTY(QString logFilterLevel READ logFilterLevel WRITE setLogFilterLevel NOTIFY logsChanged)
    Q_PROPERTY(QString logSearchQuery READ logSearchQuery WRITE setLogSearchQuery NOTIFY logsChanged)

    // Toast feedback
    Q_PROPERTY(QString toastMessage READ toastMessage NOTIFY toastChanged)
    Q_PROPERTY(QString toastSeverity READ toastSeverity NOTIFY toastChanged)

public:
    explicit Backend(kairn::IBrokerClient *broker = nullptr, IFilePicker *filePicker = nullptr,
                     bool demoMode = false, const QString &demoState = QStringLiteral("healthy"),
                     int initialPage = 0, const QString &initialDialog = {}, int initialSubTab = 0,
                     QObject *parent = nullptr);
    ~Backend() override;

    // Direct C++ accessors (used by CLI and tests)
    const QList<kairn::Profile> &profiles() const { return m_profiles; }
    const kairn::Profile &activeProfile() const { return m_activeProfile; }
    const QList<kairn::BackupRun> &backupRuns() const { return m_runs; }

    // Property getters
    bool demoMode() const { return m_demoMode; }
    QString demoState() const { return m_demoState; }
    void setDemoState(const QString &state);
    int initialPage() const { return m_initialPage; }
    int initialSubTab() const { return m_initialSubTab; }
    QString initialDialog() const { return m_initialDialog; }

    QString activeProfileId() const { return m_activeProfile.id; }
    QString activeProfileName() const { return m_activeProfile.name; }
    QString activeProfileMode() const { return kairn::profileModeToString(m_activeProfile.mode); }
    QString activeProfileConfig() const { return m_activeProfile.configPath; }
    bool isSystemProfile() const { return m_activeProfile.mode == kairn::ProfileMode::System; }
    bool hasProfiles() const { return !m_profiles.isEmpty(); }
    bool unlocked() const { return m_unlocked; }
    bool unlocking() const { return m_unlocking; }
    bool refreshing() const { return m_refreshing; }
    QString brokerError() const { return m_brokerError; }

    QString heroState() const { return m_heroState; }
    QString statusHeadline() const { return m_statusHeadline; }
    QString statusSubline() const { return m_statusSubline; }
    QString repoTargetLabel() const;
    QString lastDurationText() const;
    QString nextRunText() const;
    bool schedulePaused() const { return m_systemd.timerPaused; }
    int snapshotCount() const { return m_snapshots.size(); }
    int pinnedCount() const;
    QString latestSnapshotText() const;
    QString storedFootprintText() const;
    QString logicalFootprintText() const;
    QString savingsPercentText() const;
    QString dedupRatioText() const;
    QString compressionRatioText() const;
    double dedupBarFraction() const;
    double compressionBarFraction() const;
    QString scheduleStatusText() const;
    QString maintenanceStatusText() const;

    bool hasNetworkMount() const { return !m_mountHealth.mountPoint.isEmpty() || !m_networkSources.isEmpty(); }
    QString nasHostLabel() const;
    QString nasMountPoint() const { return m_mountHealth.mountPoint; }
    QString nasMountState() const { return kairn::mountStateToString(m_mountHealth.state); }
    QString nasMountDetail() const { return m_mountHealth.detail; }
    QStringList nasMissingPaths() const { return m_mountHealth.missingPaths; }

    QObject *profileModel() { return &m_profileModel; }
    QObject *localSourceModel() { return &m_localSourceModel; }
    QObject *networkSourceModel() { return &m_networkSourceModel; }
    QObject *recentRunModel() { return &m_recentRunModel; }
    QObject *backupRunModel() { return &m_backupRunModel; }
    QObject *logLineModel() { return &m_logLineModel; }
    QObject *snapshotModel() { return &m_snapshotModel; }
    QObject *dirEntryModel() { return &m_dirEntryModel; }
    QObject *fileVersionModel() { return &m_fileVersionModel; }

    QStringList snapshotSources() const { return m_snapshotSources; }
    QString selectedSourceFilter() const { return m_selectedSourceFilter; }
    void setSelectedSourceFilter(const QString &source);
    QString selectedSnapshotId() const { return m_selectedSnapshotId; }
    QString selectedSnapshotSource() const;
    QString selectedSnapshotTimeText() const;
    bool selectedSnapshotPinned() const;
    QString currentBrowsePath() const { return m_currentBrowsePath; }
    QVariantList breadcrumbs() const { return m_breadcrumbs; }
    QString browseFilter() const { return m_dirEntryModel.filterText(); }
    void setBrowseFilter(const QString &filter);
    bool versionDrawerOpen() const { return m_versionDrawerOpen; }
    void setVersionDrawerOpen(bool open);
    QString versionTargetPath() const { return m_versionTargetPath; }
    bool previewOpen() const { return m_previewOpen; }
    void setPreviewOpen(bool open);
    bool previewLoading() const { return m_previewLoading; }
    QString previewTitle() const { return m_previewTitle; }
    QString previewContent() const { return m_previewContent; }
    bool previewIsImage() const { return m_previewIsImage; }
    bool previewIsBinary() const { return m_previewIsBinary; }
    bool previewTooLarge() const { return m_previewTooLarge; }
    bool previewTruncated() const { return m_previewTruncated; }
    QString previewDataUri() const { return m_previewDataUri; }
    QString previewMimeType() const { return m_previewMimeType; }
    qint64 previewSizeBytes() const { return m_previewSizeBytes; }
    QString previewSizeText() const { return kairn::formatBytes(m_previewSizeBytes); }
    QString previewObjectId() const { return m_previewObjectId; }
    QString previewError() const { return m_previewError; }
    QString activeMountPoint() const { return m_activeMountPoint; }
    QString diffTitle() const { return m_diffTitle; }
    QString diffSummary() const { return m_diffSummary; }
    QStringList diffLines() const { return m_diffLines; }

    QString restoreSourceLabel() const { return m_restoreOptions.sourcePath; }
    QString restoreSubpath() const { return m_restoreOptions.subpath; }
    QString restoreDestination() const { return m_restoreOptions.destinationPath; }
    void setRestoreDestination(const QString &path);
    bool restoreInPlace() const { return m_restoreOptions.inPlace; }
    void setRestoreInPlace(bool inPlace);
    bool restoreOverwrite() const { return m_restoreOptions.overwriteExisting; }
    void setRestoreOverwrite(bool overwrite);
    bool restoreOverwriteConfirmed() const { return m_restoreOptions.overwriteConfirmed; }
    void setRestoreOverwriteConfirmed(bool confirmed);
    bool restoreSkipExisting() const { return m_restoreOptions.skipExisting; }
    void setRestoreSkipExisting(bool skip);
    bool restoreWriteAtomically() const { return m_restoreOptions.writeAtomically; }
    void setRestoreWriteAtomically(bool atomic);
    bool restoreSparseFiles() const { return m_restoreOptions.writeSparseFiles; }
    void setRestoreSparseFiles(bool sparse);
    bool restoreOwners() const { return m_restoreOptions.restoreOwners; }
    void setRestoreOwners(bool owners);
    bool restorePermissions() const { return m_restoreOptions.restorePermissions; }
    void setRestorePermissions(bool perms);
    bool restoreTimes() const { return m_restoreOptions.restoreTimes; }
    void setRestoreTimes(bool times);
    bool restoreIgnorePermErrors() const { return m_restoreOptions.ignorePermissionErrors; }
    void setRestoreIgnorePermErrors(bool ignore);
    int restoreParallel() const { return m_restoreOptions.parallel; }
    void setRestoreParallel(int parallel);
    int restoreItemCount() const { return m_restoreOptions.itemCount; }
    QString restoreEstimatedSizeText() const { return kairn::formatBytes(m_restoreOptions.estimatedBytes); }
    QString restoreAvailableSpaceText() const { return kairn::formatBytes(m_restorePlan.availableBytes); }
    bool restoreSpaceSufficient() const;
    bool restoreAllowed() const { return m_restorePlan.allowed; }
    QStringList restoreBlockingErrors() const { return m_restorePlan.blockingErrors; }
    QStringList restoreWarnings() const { return m_restorePlan.warnings; }
    bool restoreNeedsRootForOwners() const { return m_restorePlan.needsRootForOwners; }
    bool restoreCompleted() const { return m_restoreCompleted; }
    QString restoreResultSummary() const { return m_restoreResultSummary; }
    QString restoreCompletedPath() const { return m_restoreCompletedPath; }

    bool wrapperEditable() const { return m_wrapper.editable; }
    bool hasUnsavedSourceChanges() const { return !m_stagedAdds.isEmpty() || !m_stagedRemovals.isEmpty(); }
    QString unsavedChangesSummary() const;
    QString unsavedDiffPreview() const { return m_unsavedDiffPreview; }
    QString scheduleCadence() const { return m_scheduleCadence; }
    void setScheduleCadence(const QString &cadence);
    QString scheduleTime() const { return m_scheduleTime; }
    void setScheduleTime(const QString &time);
    QString scheduleOnCalendar() const { return m_scheduleOnCalendar; }
    void setScheduleOnCalendar(const QString &expr);
    QString scheduleRandomizedDelay() const { return m_scheduleRandomizedDelay; }
    void setScheduleRandomizedDelay(const QString &delay);
    bool schedulePersistent() const { return m_schedulePersistent; }
    void setSchedulePersistent(bool persistent);
    QString scheduleNiceLabel() const;
    QStringList scheduleNextRuns() const { return m_scheduleNextRuns; }
    bool scheduleHasChanges() const { return m_scheduleHasChanges; }
    QString scheduleValidationError() const { return m_scheduleValidationError; }

    bool estimating() const { return m_estimating; }
    QString estimatePath() const { return m_estimate.sourcePath; }
    bool estimateIsPendingAdd() const { return m_estimateIsPendingAdd; }
    bool estimateIsNetwork() const { return m_estimateIsNetwork; }
    bool estimateSkipOffline() const { return m_estimateSkipOffline; }
    void setEstimateSkipOffline(bool skip);
    qint64 estimateIncludedFiles() const { return m_estimate.includedFiles; }
    QString estimateIncludedSizeText() const { return kairn::formatBytes(m_estimate.includedBytes); }
    qint64 estimateExcludedFiles() const { return m_estimate.excludedFiles; }
    QString estimateExcludedSizeText() const { return kairn::formatBytes(m_estimate.excludedBytes); }
    QString estimateUploadTime() const { return m_estimate.estimatedUploadTime; }
    QStringList estimateSampleExcluded() const { return m_estimate.sampleExcluded; }

    QStringList policyTargets() const { return m_policyTargets; }
    QString selectedPolicyTarget() const { return m_selectedPolicyTarget; }
    void setSelectedPolicyTarget(const QString &target);
    bool policyIsGlobal() const { return m_policy.isGlobal; }
    int keepLatest() const { return m_policy.keepLatest; }
    void setKeepLatest(int v);
    bool keepLatestOverridden() const { return m_policy.keepLatestOverridden; }
    int keepHourly() const { return m_policy.keepHourly; }
    void setKeepHourly(int v);
    bool keepHourlyOverridden() const { return m_policy.keepHourlyOverridden; }
    int keepDaily() const { return m_policy.keepDaily; }
    void setKeepDaily(int v);
    bool keepDailyOverridden() const { return m_policy.keepDailyOverridden; }
    int keepWeekly() const { return m_policy.keepWeekly; }
    void setKeepWeekly(int v);
    bool keepWeeklyOverridden() const { return m_policy.keepWeeklyOverridden; }
    int keepMonthly() const { return m_policy.keepMonthly; }
    void setKeepMonthly(int v);
    bool keepMonthlyOverridden() const { return m_policy.keepMonthlyOverridden; }
    int keepAnnual() const { return m_policy.keepAnnual; }
    void setKeepAnnual(int v);
    bool keepAnnualOverridden() const { return m_policy.keepAnnualOverridden; }
    QString retentionSummary() const;
    bool retentionPruneRisk() const { return m_retentionPruneRisk; }
    QStringList ignoreRules() const { return m_policy.ignoreRules; }
    bool ignoreRulesOverridden() const { return m_policy.ignoreRulesOverridden; }
    QStringList dotIgnoreFiles() const { return m_policy.dotIgnoreFiles; }
    bool ignoreCacheDirs() const { return m_policy.ignoreCacheDirs; }
    void setIgnoreCacheDirs(bool ignore);
    bool ignoreCacheDirsOverridden() const { return m_policy.ignoreCacheDirsOverridden; }
    bool policyHasChanges() const { return m_policyHasChanges; }

    QVariantList funnelSeries() const { return m_funnelSeries; }
    QVariantList sourceFootprintSeries() const { return m_sourceFootprintSeries; }
    QVariantList trendSeries() const { return m_trendSeries; }
    QString repoStorageType() const { return m_repoStatus.storageType; }
    QString repoStorageDesc() const { return m_repoStatus.storageDescription; }
    QString repoEncryption() const { return m_repoStatus.encryptionAlgorithm; }
    QString repoHash() const { return m_repoStatus.hashAlgorithm; }
    QString repoSplitter() const { return m_repoStatus.splitter; }
    QString repoFormatVersion() const { return m_repoStatus.formatVersion; }
    QString maintOwner() const { return m_maintenance.owner; }
    QString maintQuickSummary() const;
    QString maintFullSummary() const;
    int verifyPercent() const { return m_verifyPercent; }
    void setVerifyPercent(int pct);
    bool isCloudRepo() const;

    bool jobActive() const { return m_job.state == QStringLiteral("running"); }
    QString jobKind() const { return m_job.kind; }
    QString jobTitle() const;
    double jobPercent() const { return m_job.percent; }
    QString jobProgressText() const;
    QString jobThroughputText() const;
    QString jobCurrentPath() const { return m_job.currentPath; }
    QString jobMessage() const { return m_job.message; }
    bool hasDiagnosticIssue() const { return m_diagnostic.category != kairn::DiagnosticCategory::None; }
    QString diagnosticCategory() const { return kairn::diagnosticCategoryToString(m_diagnostic.category); }
    QString diagnosticSeverity() const { return m_diagnostic.severity; }
    QString diagnosticTitle() const { return m_diagnostic.title; }
    QString diagnosticSummary() const { return m_diagnostic.summary; }
    QString diagnosticOffendingPath() const { return m_diagnostic.offendingPath; }
    QString diagnosticRemediation() const { return m_diagnostic.remediation; }
    int selectedRunIndex() const { return m_selectedRunIndex; }
    void setSelectedRunIndex(int index);
    QString selectedRunTitle() const;
    QString selectedRunMeta() const;
    QString logFilterLevel() const { return m_logFilterLevel; }
    void setLogFilterLevel(const QString &level);
    QString logSearchQuery() const { return m_logSearchQuery; }
    void setLogSearchQuery(const QString &query);

    QString toastMessage() const { return m_toastMessage; }
    QString toastSeverity() const { return m_toastSeverity; }

    // Q_INVOKABLE Actions
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void toggleUnlock();
    Q_INVOKABLE void unlockRepository();
    Q_INVOKABLE void lockRepository();
    Q_INVOKABLE void switchProfile(const QString &profileId);
    Q_INVOKABLE void addCustomProfile(const QString &name, const QString &configPath, bool systemMode);
    Q_INVOKABLE void pickProfileConfigFile();

    // Backup & Schedule actions
    Q_INVOKABLE void startBackupNow();
    Q_INVOKABLE void cancelActiveJob();
    Q_INVOKABLE void togglePauseSchedule();
    Q_INVOKABLE void applyScheduleChanges();
    Q_INVOKABLE void discardScheduleChanges();

    // Snapshots & File Browser actions
    Q_INVOKABLE void selectSnapshot(const QString &snapshotId);
    Q_INVOKABLE void browseInto(const QString &fullPath, const QString &objectId = {});
    Q_INVOKABLE void browseUp();
    Q_INVOKABLE void openVersionHistory(const QString &fullPath);
    Q_INVOKABLE void previewEntry(const QString &fullPath, const QString &objectId, qint64 sizeBytes = -1);
    Q_INVOKABLE void prepareRestoreForPreview();
    Q_INVOKABLE void togglePinSelectedSnapshot();
    Q_INVOKABLE void diffSelectedSnapshotVsPrevious();
    Q_INVOKABLE void deleteSelectedSnapshot();
    Q_INVOKABLE void mountSelectedSnapshot();
    Q_INVOKABLE void unmountActiveMount();
    Q_INVOKABLE void openPathInFileManager(const QString &path);

    // Safe Restore Wizard actions
    Q_INVOKABLE void prepareRestoreForSelection();
    Q_INVOKABLE void prepareRestoreForVersion(const QString &objectId, const QString &fullPath, qint64 sizeBytes);
    Q_INVOKABLE void pickRestoreDestination();
    Q_INVOKABLE void setAvailableSpaceOverrideForTest(qint64 bytes);
    Q_INVOKABLE void executeRestore();

    // Sources & Estimate actions
    Q_INVOKABLE void requestAddSourceFolder();
    Q_INVOKABLE void stageAddSource(const QString &path, bool isNetwork, bool skipOffline);
    Q_INVOKABLE void stageRemoveSource(const QString &path);
    Q_INVOKABLE void runEstimate(const QString &path, bool pendingAdd = false);
    Q_INVOKABLE void confirmEstimatedAdd();
    Q_INVOKABLE void applyStagedSourceChanges();
    Q_INVOKABLE void discardStagedSourceChanges();

    // Policy & Maintenance actions
    Q_INVOKABLE void resetPolicyField(const QString &field);
    Q_INVOKABLE void addIgnoreRule(const QString &pattern);
    Q_INVOKABLE void removeIgnoreRule(int index);
    Q_INVOKABLE void applyIgnorePreset(const QString &presetId);
    Q_INVOKABLE void toggleDotIgnoreFile(const QString &filename);
    Q_INVOKABLE void savePolicy();
    Q_INVOKABLE void discardPolicyChanges();
    Q_INVOKABLE void runMaintenance(bool full);
    Q_INVOKABLE void runVerifyIntegrity();

    // Activity & Diagnostics actions
    Q_INVOKABLE void copyLogsToClipboard();
    Q_INVOKABLE void copyDiagnosticToClipboard();
    Q_INVOKABLE void requestExportDiagnostics();
    Q_INVOKABLE bool exportDiagnosticsToFile(const QString &filePath);
    Q_INVOKABLE void dismissToast();

signals:
    void stateChanged();
    void profileChanged();
    void unlockedChanged();
    void snapshotsChanged();
    void browserChanged();
    void restorePlanChanged();
    void sourcesChanged();
    void scheduleChanged();
    void estimateChanged();
    void policyChanged();
    void statsChanged();
    void jobChanged();
    void diagnosticsChanged();
    void runsChanged();
    void logsChanged();
    void toastChanged();

    void openRestoreDialogRequested();
    void openEstimateDialogRequested();
    void openDiffDialogRequested();
    void profileConfigPicked(const QString &path);

private:
    enum class PickerPurpose {
        None,
        AddSourceFolder,
        RestoreDestination,
        ExportDiagnostics,
        ProfileConfigFile,
    };

    void loadDemoDataset(const QString &state);
    void loadTier1RealData();
    void loadTier2UnlockedData();
    void rebuildHeroState();
    void rebuildSourceModels();
    void rebuildStorageSeries();
    void rebuildBreadcrumbs();
    void recomputeRestorePlan();
    void recomputeSourceDiff();
    void recomputeSchedulePreview();
    void updateEventLoopLocker();
    void showToast(const QString &message, const QString &severity = QStringLiteral("info"));
    void handleBrokerNotification(const kairn::RpcNotification &n);
    void loadDemoDirectory(const QString &snapshotId, const QString &path);
    void populateDemoVersions(const QString &fullPath);

    kairn::IBrokerClient *m_broker = nullptr;
    IFilePicker *m_filePicker = nullptr;
    PickerPurpose m_pickerPurpose = PickerPurpose::None;

    bool m_demoMode = false;
    QString m_demoState = QStringLiteral("healthy");
    int m_initialPage = 0;
    int m_initialSubTab = 0;
    QString m_initialDialog;

    kairn::ProfileStore m_profileStore;
    kairn::SystemdClient m_systemdClient;
    kairn::MountMonitor m_mountMonitor;

    QList<kairn::Profile> m_profiles;
    kairn::Profile m_activeProfile;
    bool m_unlocked = false;
    bool m_unlocking = false;
    bool m_refreshing = false;
    QString m_brokerError;

    kairn::RepoStatus m_repoStatus;
    kairn::SystemdStatus m_systemd;
    kairn::WrapperConfig m_wrapper;
    kairn::MountHealth m_mountHealth;
    QList<kairn::SourceEntry> m_localSources;
    QList<kairn::SourceEntry> m_networkSources;
    QList<kairn::SnapshotInfo> m_snapshots;
    QList<kairn::BackupRun> m_runs;
    kairn::StorageStats m_stats;
    kairn::MaintenanceInfo m_maintenance;
    kairn::DiagnosticIssue m_diagnostic;
    kairn::JobProgress m_job;

    QString m_heroState = QStringLiteral("protected");
    QString m_statusHeadline;
    QString m_statusSubline;

    // Models
    kairn::ProfileListModel m_profileModel;
    kairn::SourceListModel m_localSourceModel;
    kairn::SourceListModel m_networkSourceModel;
    kairn::BackupRunModel m_recentRunModel;
    kairn::BackupRunModel m_backupRunModel;
    kairn::LogLineModel m_logLineModel;
    kairn::SnapshotListModel m_snapshotModel;
    kairn::DirEntryListModel m_dirEntryModel;
    kairn::FileVersionModel m_fileVersionModel;

    // Snapshot explorer state
    QStringList m_snapshotSources;
    QString m_selectedSourceFilter = QStringLiteral("all");
    QString m_selectedSnapshotId;
    QString m_currentBrowsePath;
    QVariantList m_breadcrumbs;
    bool m_versionDrawerOpen = false;
    QString m_versionTargetPath;
    bool m_previewOpen = false;
    bool m_previewLoading = false;
    QString m_previewTitle;
    QString m_previewContent;
    bool m_previewIsImage = false;
    bool m_previewIsBinary = false;
    bool m_previewTooLarge = false;
    bool m_previewTruncated = false;
    QString m_previewDataUri;
    QString m_previewMimeType;
    qint64 m_previewSizeBytes = -1;
    QString m_previewObjectId;
    QString m_previewError;
    quint64 m_previewRequestSeq = 0;
    QString m_activeMountPoint;
    QString m_diffTitle;
    QString m_diffSummary;
    QStringList m_diffLines;

    // Restore wizard state
    kairn::RestoreOptions m_restoreOptions;
    kairn::RestorePlan m_restorePlan;
    qint64 m_availableSpaceOverride = -1;
    bool m_restoreCompleted = false;
    QString m_restoreResultSummary;
    QString m_restoreCompletedPath;

    // Staged source edits & schedule editor
    QSet<QString> m_stagedAdds;
    QSet<QString> m_stagedRemovals;
    QHash<QString, bool> m_stagedAddIsNetwork;
    QHash<QString, bool> m_stagedAddSkipOffline;
    QString m_unsavedDiffPreview;
    QString m_scheduleCadence = QStringLiteral("daily");
    QString m_scheduleTime = QStringLiteral("03:15");
    QString m_scheduleOnCalendar = QStringLiteral("*-*-* 03:15:00");
    QString m_scheduleRandomizedDelay = QStringLiteral("15m");
    bool m_schedulePersistent = true;
    QStringList m_scheduleNextRuns;
    bool m_scheduleHasChanges = false;
    QString m_scheduleValidationError;

    // Estimate dialog
    bool m_estimating = false;
    kairn::EstimateResult m_estimate;
    bool m_estimateIsPendingAdd = false;
    bool m_estimateIsNetwork = false;
    bool m_estimateSkipOffline = true;

    // Policy editor
    QStringList m_policyTargets;
    QString m_selectedPolicyTarget = QStringLiteral("global");
    kairn::PolicyConfig m_policy;
    kairn::PolicyConfig m_savedPolicy;
    kairn::PolicyConfig m_globalPolicy;
    bool m_retentionPruneRisk = false;
    bool m_policyHasChanges = false;

    // Analytics & maintenance
    QVariantList m_funnelSeries;
    QVariantList m_sourceFootprintSeries;
    QVariantList m_trendSeries;
    int m_verifyPercent = 0;

    // Activity & Logs
    int m_selectedRunIndex = 0;
    QString m_logFilterLevel = QStringLiteral("all");
    QString m_logSearchQuery;

    // Toast & active job event-loop locker
    QString m_toastMessage;
    QString m_toastSeverity = QStringLiteral("info");
    std::unique_ptr<QEventLoopLocker> m_jobLocker;
};
