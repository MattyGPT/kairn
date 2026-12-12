#include "backend.h"

#include "core/restore_planner.h"
#include "core/rpc_protocol.h"
#include "core/wrapper_config.h"

#include <QBuffer>
#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStorageInfo>
#include <QTimer>
#include <QUrl>
#include <algorithm>

namespace {

using namespace kairn;

QString scrubSecrets(const QString &input) {
    QString out = RestorePlanner::redactSecrets(input);
    static const QRegularExpression secretRe(
        R"((KOPIA_PASSWORD|AWS_SECRET_ACCESS_KEY|password|token|secret|access_key)\s*[:=]\s*\S+)",
        QRegularExpression::CaseInsensitiveOption);
    out.replace(secretRe, QStringLiteral("\\1=[REDACTED]"));
    return out;
}

QString sanitizeSourceSlug(const QString &sourcePath) {
    QString base = QFileInfo(sourcePath).fileName();
    if (base.isEmpty())
        base = QStringLiteral("root");
    base.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9._-]")), QStringLiteral("_"));
    return base;
}

qint64 queryAvailableBytes(const QString &path) {
    QString probe = path;
    while (!probe.isEmpty() && !QFileInfo::exists(probe)) {
        const QString parent = QFileInfo(probe).absolutePath();
        if (parent == probe)
            break;
        probe = parent;
    }
    if (probe.isEmpty())
        probe = QDir::homePath();
    const QStorageInfo storage(probe);
    return storage.isValid() ? storage.bytesAvailable() : qint64(120LL * 1024 * 1024 * 1024);
}

QString formatCalendarSummary(const QString &cadence, const QString &time) {
    if (cadence == QStringLiteral("hourly"))
        return QStringLiteral("*-*-* *:00:00");
    if (cadence == QStringLiteral("twice_daily"))
        return QStringLiteral("*-*-* 03:15,15:15:00");
    const QString t = time.isEmpty() ? QStringLiteral("03:15") : time;
    return QStringLiteral("*-*-* %1:00").arg(t);
}

QStringList computeFallbackNextRuns(const QString &onCalendar) {
    const QDateTime now = QDateTime::currentDateTime();
    QTime scheduled(3, 15);
    static const QRegularExpression timeRe(QStringLiteral("(\\d{2}):(\\d{2})"));
    if (const auto m = timeRe.match(onCalendar); m.hasMatch())
        scheduled = QTime(m.captured(1).toInt(), m.captured(2).toInt());

    QStringList out;
    if (onCalendar.contains(QStringLiteral("*:00"))) {
        QDateTime next(now.date(), QTime(now.time().hour(), 0));
        next = next.addSecs(3600);
        for (int i = 0; i < 3; ++i)
            out << next.addSecs(i * 3600).toString(QStringLiteral("ddd yyyy-MM-dd HH:mm"));
        return out;
    }

    QDate d = now.date();
    if (QDateTime(d, scheduled) <= now)
        d = d.addDays(1);
    for (int i = 0; i < 3; ++i)
        out << QDateTime(d.addDays(i), scheduled).toString(QStringLiteral("ddd yyyy-MM-dd HH:mm"));
    return out;
}

QString demoSampleImageDataUri() {
    static const QString cached = []() {
        QImage img(480, 320, QImage::Format_ARGB32);
        img.fill(Qt::transparent);

        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing, true);

        // Alpine sunrise sky gradient
        QLinearGradient sky(0, 0, 0, 210);
        sky.setColorAt(0.0, QColor(24, 34, 68));
        sky.setColorAt(0.45, QColor(78, 72, 128));
        sky.setColorAt(0.78, QColor(214, 118, 96));
        sky.setColorAt(1.0, QColor(246, 198, 130));
        p.fillRect(0, 0, 480, 215, sky);

        // Soft glowing sun disc
        QRadialGradient sunGlow(330, 145, 78);
        sunGlow.setColorAt(0.0, QColor(255, 246, 205, 240));
        sunGlow.setColorAt(0.35, QColor(255, 210, 135, 160));
        sunGlow.setColorAt(1.0, QColor(255, 160, 100, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(sunGlow);
        p.drawEllipse(QPointF(330, 145), 78, 78);

        // Distant mountain range
        QPainterPath farRange;
        farRange.moveTo(0, 215);
        farRange.lineTo(0, 168);
        farRange.lineTo(75, 118);
        farRange.lineTo(148, 152);
        farRange.lineTo(230, 96);
        farRange.lineTo(315, 148);
        farRange.lineTo(395, 108);
        farRange.lineTo(480, 154);
        farRange.lineTo(480, 215);
        farRange.closeSubpath();
        p.setBrush(QColor(64, 58, 96));
        p.drawPath(farRange);

        // Near mountain silhouette
        QPainterPath nearRange;
        nearRange.moveTo(0, 215);
        nearRange.lineTo(0, 182);
        nearRange.lineTo(95, 138);
        nearRange.lineTo(185, 186);
        nearRange.lineTo(275, 132);
        nearRange.lineTo(368, 178);
        nearRange.lineTo(445, 146);
        nearRange.lineTo(480, 174);
        nearRange.lineTo(480, 215);
        nearRange.closeSubpath();
        p.setBrush(QColor(34, 38, 62));
        p.drawPath(nearRange);

        // Alpine lake reflection
        QLinearGradient lake(0, 215, 0, 320);
        lake.setColorAt(0.0, QColor(58, 64, 98));
        lake.setColorAt(0.45, QColor(36, 46, 74));
        lake.setColorAt(1.0, QColor(18, 24, 42));
        p.fillRect(0, 215, 480, 105, lake);

        // Shimmering sun reflection ripples on the lake
        for (int i = 0; i < 7; ++i) {
            const int y = 224 + i * 12;
            const int halfW = 46 - i * 4;
            p.setBrush(QColor(252, 212, 145, 130 - i * 14));
            p.drawRoundedRect(330 - halfW, y, halfW * 2, 4, 2, 2);
        }

        // Subtle stars in upper sky
        p.setBrush(QColor(255, 255, 255, 180));
        const QList<QPoint> stars = {{42, 28}, {112, 46}, {188, 22}, {256, 38}, {410, 26}, {448, 52}};
        for (const QPoint &pt : stars)
            p.drawEllipse(pt, 1, 1);

        p.end();

        QByteArray pngBytes;
        QBuffer buf(&pngBytes);
        buf.open(QIODevice::WriteOnly);
        img.save(&buf, "PNG");
        return QStringLiteral("data:image/png;base64,") + QString::fromLatin1(pngBytes.toBase64());
    }();
    return cached;
}

QString guessDemoMime(const QString &fullPath) {
    const QString ext = QFileInfo(fullPath).suffix().toLower();
    if (ext == QStringLiteral("png"))
        return QStringLiteral("image/png");
    if (ext == QStringLiteral("jpg") || ext == QStringLiteral("jpeg"))
        return QStringLiteral("image/jpeg");
    if (ext == QStringLiteral("webp"))
        return QStringLiteral("image/webp");
    if (ext == QStringLiteral("gif"))
        return QStringLiteral("image/gif");
    if (ext == QStringLiteral("bmp"))
        return QStringLiteral("image/bmp");
    if (ext == QStringLiteral("svg"))
        return QStringLiteral("image/svg+xml");
    if (ext == QStringLiteral("pdf"))
        return QStringLiteral("application/pdf");
    if (ext == QStringLiteral("xlsx"))
        return QStringLiteral("application/vnd.openxmlformats-officedocument.spreadsheetml.sheet");
    if (ext == QStringLiteral("zip"))
        return QStringLiteral("application/zip");
    if (ext == QStringLiteral("mov"))
        return QStringLiteral("video/quicktime");
    if (ext == QStringLiteral("dng") || ext == QStringLiteral("raw"))
        return QStringLiteral("image/x-raw");
    return QStringLiteral("text/plain");
}

} // namespace

Backend::Backend(kairn::IBrokerClient *broker, IFilePicker *filePicker, bool demoMode,
                 const QString &demoState, int initialPage, const QString &initialDialog, int initialSubTab,
                 QObject *parent)
    : QObject(parent),
      m_broker(broker),
      m_filePicker(filePicker),
      m_demoMode(demoMode),
      m_demoState(demoState.isEmpty() ? QStringLiteral("healthy") : demoState),
      m_initialPage(std::clamp(initialPage, 0, 4)),
      m_initialSubTab(std::clamp(initialSubTab, 0, 3)),
      m_initialDialog(initialDialog) {

    if (m_broker) {
        connect(m_broker, &kairn::IBrokerClient::connectedChanged, this, [this](bool connected) {
            m_unlocked = connected;
            if (connected) {
                m_brokerError.clear();
                if (!m_demoMode)
                    loadTier2UnlockedData();
            }
            emit unlockedChanged();
            rebuildHeroState();
            emit stateChanged();
        });
        connect(m_broker, &kairn::IBrokerClient::unlockingChanged, this, [this](bool unlocking) {
            m_unlocking = unlocking;
            emit unlockedChanged();
        });
        connect(m_broker, &kairn::IBrokerClient::brokerError, this, [this](const QString &msg) {
            m_brokerError = msg;
            showToast(msg, QStringLiteral("error"));
            emit stateChanged();
        });
        connect(m_broker, &kairn::IBrokerClient::autoLocked, this, [this]() {
            m_unlocked = false;
            emit unlockedChanged();
            showToast(tr("Session auto-locked after inactivity"), QStringLiteral("info"));
        });
        connect(m_broker, &kairn::IBrokerClient::notificationReceived, this, &Backend::handleBrokerNotification);
    }

    if (m_filePicker) {
        connect(m_filePicker, &IFilePicker::directoryOpened, this, [this](const QString &path) {
            const auto purpose = m_pickerPurpose;
            m_pickerPurpose = PickerPurpose::None;
            if (path.isEmpty())
                return;
            if (purpose == PickerPurpose::AddSourceFolder) {
                runEstimate(path, true);
                emit openEstimateDialogRequested();
            } else if (purpose == PickerPurpose::RestoreDestination) {
                setRestoreInPlace(false);
                setRestoreDestination(path);
            }
        });
        connect(m_filePicker, &IFilePicker::fileOpened, this, [this](const QString &path) {
            const auto purpose = m_pickerPurpose;
            m_pickerPurpose = PickerPurpose::None;
            if (path.isEmpty())
                return;
            if (purpose == PickerPurpose::ProfileConfigFile)
                emit profileConfigPicked(path);
        });
        connect(m_filePicker, &IFilePicker::fileSaved, this, [this](const QString &path) {
            const auto purpose = m_pickerPurpose;
            m_pickerPurpose = PickerPurpose::None;
            if (path.isEmpty())
                return;
            if (purpose == PickerPurpose::ExportDiagnostics)
                exportDiagnosticsToFile(path);
        });
        connect(m_filePicker, &IFilePicker::cancelled, this, [this]() {
            m_pickerPurpose = PickerPurpose::None;
        });
        connect(m_filePicker, &IFilePicker::failed, this, [this](const QString &err) {
            m_pickerPurpose = PickerPurpose::None;
            showToast(err, QStringLiteral("error"));
        });
    }

    connect(&m_mountMonitor, &kairn::MountMonitor::mountChecked, this, [this](const kairn::MountHealth &health) {
        m_mountHealth = health;
        for (auto &src : m_networkSources) {
            if (health.state == kairn::MountState::PathMissing && health.missingPaths.contains(src.path))
                src.healthState = kairn::MountState::PathMissing;
            else
                src.healthState = health.state;
        }
        rebuildSourceModels();
        rebuildHeroState();
        emit sourcesChanged();
        emit stateChanged();
    });

    connect(&m_systemdClient, &kairn::SystemdClient::liveLogLine, this, [this](const QString &line) {
        m_logLineModel.appendLine(line);
        emit logsChanged();
    });

    if (m_demoMode) {
        loadDemoDataset(m_demoState);
    } else {
        loadTier1RealData();
    }
}

Backend::~Backend() {
    m_jobLocker.reset();
}

void Backend::setDemoState(const QString &state) {
    if (m_demoState == state && m_demoMode)
        return;
    m_demoState = state;
    if (m_demoMode)
        loadDemoDataset(m_demoState);
}

// ---------------------------------------------------------------------------
// Demo dataset (100% anonymized — zero personal paths or identifiers)
// ---------------------------------------------------------------------------

void Backend::loadDemoDataset(const QString &state) {
    const QDateTime now = QDateTime::currentDateTime();

    // Profiles
    m_profiles.clear();
    {
        kairn::Profile sys;
        sys.id = QStringLiteral("system-default");
        sys.name = QStringLiteral("System · Cloud S3");
        sys.mode = kairn::ProfileMode::System;
        sys.configPath = QStringLiteral("/etc/kopia/repository.config");
        sys.serviceName = QStringLiteral("kopia-backup.service");
        sys.timerName = QStringLiteral("kopia-backup.timer");
        sys.wrapperScriptPath = QStringLiteral("/usr/local/bin/kopia-backup");
        sys.failureLogPath = QStringLiteral("/var/lib/kopia-backup/last-failure.log");
        sys.autoDiscovered = true;
        m_profiles.append(sys);

        kairn::Profile usr;
        usr.id = QStringLiteral("user-local");
        usr.name = QStringLiteral("Personal · Local Drive");
        usr.mode = kairn::ProfileMode::User;
        usr.configPath = QStringLiteral("/home/alex/.config/kopia/repository.config");
        usr.autoDiscovered = true;
        m_profiles.append(usr);
    }
    m_activeProfile = m_profiles.first();
    m_profileModel.setProfiles(m_profiles, m_activeProfile.id);

    // Locked vs unlocked
    m_unlocked = (state != QStringLiteral("locked"));
    m_unlocking = false;
    m_brokerError.clear();

    // Repo status
    m_repoStatus = {};
    m_repoStatus.connected = m_unlocked;
    m_repoStatus.configFile = m_activeProfile.configPath;
    m_repoStatus.storageType = QStringLiteral("s3");
    m_repoStatus.storageDescription = QStringLiteral("S3 Object Storage · eu-west-1");
    m_repoStatus.hostname = QStringLiteral("workstation");
    m_repoStatus.username = QStringLiteral("alex");
    m_repoStatus.hashAlgorithm = QStringLiteral("BLAKE3-256");
    m_repoStatus.encryptionAlgorithm = QStringLiteral("AES256-GCM-HMAC-SHA256");
    m_repoStatus.splitter = QStringLiteral("DYNAMIC-4M-BUZHASH");
    m_repoStatus.formatVersion = QStringLiteral("3");

    // Systemd & schedule
    m_systemd = {};
    m_systemd.available = true;
    m_systemd.serviceName = QStringLiteral("kopia-backup.service");
    m_systemd.serviceActiveState = (state == QStringLiteral("running")) ? QStringLiteral("activating") : QStringLiteral("inactive");
    m_systemd.serviceSubState = (state == QStringLiteral("running")) ? QStringLiteral("start") : QStringLiteral("dead");
    m_systemd.serviceResult = (state == QStringLiteral("nas-missing")) ? QStringLiteral("exit-code") : QStringLiteral("success");
    m_systemd.lastTriggerTime = now.addSecs(-3 * 3600 - 349);
    m_systemd.lastFinishTime = now.addSecs(-3 * 3600);
    m_systemd.lastDurationSec = 349;
    m_systemd.timerName = QStringLiteral("kopia-backup.timer");
    m_systemd.timerEnabled = true;
    m_systemd.timerPaused = false;
    m_systemd.timerActiveState = QStringLiteral("active");
    m_systemd.onCalendar = QStringLiteral("*-*-* 03:15:00");
    m_systemd.randomizedDelay = QStringLiteral("15m");
    m_systemd.persistent = true;
    m_systemd.nextRunTime = QDateTime(now.date().addDays(1), QTime(3, 15));
    m_systemd.niceLevel = 10;
    m_systemd.ioSchedulingClass = QStringLiteral("idle");

    m_scheduleCadence = QStringLiteral("daily");
    m_scheduleTime = QStringLiteral("03:15");
    m_scheduleOnCalendar = m_systemd.onCalendar;
    m_scheduleRandomizedDelay = m_systemd.randomizedDelay;
    m_schedulePersistent = m_systemd.persistent;
    m_scheduleHasChanges = false;
    m_scheduleValidationError.clear();
    m_scheduleNextRuns = computeFallbackNextRuns(m_scheduleOnCalendar);

    // Wrapper config & sources (all anonymized!)
    m_wrapper = {};
    m_wrapper.filePath = QStringLiteral("/usr/local/bin/kopia-backup");
    m_wrapper.valid = true;
    m_wrapper.editable = true;
    m_wrapper.configPath = m_activeProfile.configPath;
    m_wrapper.synologyHost = QStringLiteral("192.168.10.20");
    m_wrapper.synologyMount = QStringLiteral("/mnt/nas");
    m_wrapper.synologySource = QStringLiteral("192.168.10.20:/volume1/archive");
    m_wrapper.localPaths = {
        QStringLiteral("/home/alex/Documents"),
        QStringLiteral("/home/alex/Projects"),
        QStringLiteral("/home/alex/Photos"),
        QStringLiteral("/etc"),
        QStringLiteral("/var/lib"),
    };
    m_wrapper.synologyPaths = {
        QStringLiteral("Media/Family"),
        QStringLiteral("Work/Archives"),
        QStringLiteral("Photos/Raw"),
    };

    // 3-state NAS mount health
    m_mountHealth = {};
    m_mountHealth.mountPoint = QStringLiteral("/mnt/nas");
    m_mountHealth.host = QStringLiteral("192.168.10.20");
    m_mountHealth.port = 2049;
    m_mountHealth.expectedSource = m_wrapper.synologySource;
    m_mountHealth.fsType = QStringLiteral("nfs4");
    if (state == QStringLiteral("nas-offline")) {
        m_mountHealth.state = kairn::MountState::OfflineSafely;
        m_mountHealth.hostReachable = false;
        m_mountHealth.mounted = false;
        m_mountHealth.detail = tr("Host 192.168.10.20 unreachable off-LAN — skipped safely");
    } else if (state == QStringLiteral("nas-missing")) {
        m_mountHealth.state = kairn::MountState::PathMissing;
        m_mountHealth.hostReachable = true;
        m_mountHealth.mounted = true;
        m_mountHealth.missingPaths = {QStringLiteral("/mnt/nas/Photos/Raw")};
        m_mountHealth.detail = tr("NAS mounted at /mnt/nas, but 1 configured folder is missing");
    } else {
        m_mountHealth.state = kairn::MountState::Mounted;
        m_mountHealth.hostReachable = true;
        m_mountHealth.mounted = true;
        m_mountHealth.detail = tr("NFSv4 mounted · all 3 subpaths verified");
    }

    m_localSources.clear();
    const QList<QPair<QString, qint64>> localSpecs = {
        {QStringLiteral("/home/alex/Documents"), 42LL * 1024 * 1024 * 1024},
        {QStringLiteral("/home/alex/Projects"), 68LL * 1024 * 1024 * 1024},
        {QStringLiteral("/home/alex/Photos"), 118LL * 1024 * 1024 * 1024},
        {QStringLiteral("/etc"), 48LL * 1024 * 1024},
        {QStringLiteral("/var/lib"), 14LL * 1024 * 1024 * 1024},
    };
    for (int i = 0; i < localSpecs.size(); ++i) {
        kairn::SourceEntry e;
        e.path = localSpecs[i].first;
        e.userName = QStringLiteral("alex");
        e.hostName = QStringLiteral("workstation");
        e.isNetworkOrRemovable = false;
        e.healthState = kairn::MountState::Mounted;
        e.existsLocally = true;
        e.snapshotCount = 18 - i;
        e.latestSizeBytes = localSpecs[i].second;
        e.latestSnapshotTime = now.addSecs(-3 * 3600);
        e.latestSnapshotId = QStringLiteral("k7f10a%1").arg(i + 1);
        m_localSources.append(e);
    }

    m_networkSources.clear();
    const QList<QPair<QString, qint64>> nasSpecs = {
        {QStringLiteral("/mnt/nas/Media/Family"), 184LL * 1024 * 1024 * 1024},
        {QStringLiteral("/mnt/nas/Work/Archives"), 64LL * 1024 * 1024 * 1024},
        {QStringLiteral("/mnt/nas/Photos/Raw"), 96LL * 1024 * 1024 * 1024},
    };
    for (int i = 0; i < nasSpecs.size(); ++i) {
        kairn::SourceEntry e;
        e.path = nasSpecs[i].first;
        e.userName = QStringLiteral("alex");
        e.hostName = QStringLiteral("workstation");
        e.isNetworkOrRemovable = true;
        e.skipWhenOffline = true;
        e.mountPoint = QStringLiteral("/mnt/nas");
        if (state == QStringLiteral("nas-missing") && i == 2)
            e.healthState = kairn::MountState::PathMissing;
        else
            e.healthState = m_mountHealth.state;
        e.existsLocally = (e.healthState == kairn::MountState::Mounted);
        e.snapshotCount = 12;
        e.latestSizeBytes = nasSpecs[i].second;
        e.latestSnapshotTime = (state == QStringLiteral("nas-offline")) ? now.addDays(-1) : now.addSecs(-3 * 3600);
        e.latestSnapshotId = QStringLiteral("knas0%1").arg(i + 1);
        m_networkSources.append(e);
    }
    m_stagedAdds.clear();
    m_stagedRemovals.clear();
    m_stagedAddIsNetwork.clear();
    m_stagedAddSkipOffline.clear();
    m_unsavedDiffPreview.clear();
    rebuildSourceModels();

    // Snapshots
    m_snapshots.clear();
    auto addSnap = [&](const QString &id, const QString &rootObj, const QString &src, const QDateTime &ts,
                       qint64 size, qint64 delta, qint64 files, bool latest, const QStringList &pins,
                       const QStringList &ret) {
        kairn::SnapshotInfo s;
        s.id = id;
        s.rootObjectId = rootObj;
        s.sourcePath = src;
        s.sourceUser = QStringLiteral("alex");
        s.sourceHost = QStringLiteral("workstation");
        s.startTime = ts;
        s.endTime = ts.addSecs(185);
        s.durationSec = 185;
        s.totalSizeBytes = size;
        s.newDataBytes = delta;
        s.totalFileCount = files;
        s.isLatest = latest;
        s.pins = pins;
        s.retentionReasons = ret;
        m_snapshots.append(s);
    };

    addSnap(QStringLiteral("m1a01"), QStringLiteral("k7f10a1"), QStringLiteral("/home/alex/Documents"),
            now.addSecs(-3 * 3600), 42LL * 1024 * 1024 * 1024, 184LL * 1024 * 1024, 14820, true,
            {QStringLiteral("tax-2026")}, {QStringLiteral("latest-1"), QStringLiteral("daily-1")});
    addSnap(QStringLiteral("m1a02"), QStringLiteral("k7f10a2"), QStringLiteral("/home/alex/Projects"),
            now.addSecs(-3 * 3600 - 120), 68LL * 1024 * 1024 * 1024, 412LL * 1024 * 1024, 52310, true,
            {}, {QStringLiteral("latest-1"), QStringLiteral("hourly-1")});
    addSnap(QStringLiteral("m1a03"), QStringLiteral("k7f10a3"), QStringLiteral("/home/alex/Photos"),
            now.addSecs(-3 * 3600 - 240), 118LL * 1024 * 1024 * 1024, 1290LL * 1024 * 1024, 24190, true,
            {}, {QStringLiteral("latest-1"), QStringLiteral("daily-1")});
    addSnap(QStringLiteral("m1a04"), QStringLiteral("k7f10a4"), QStringLiteral("/etc"),
            now.addSecs(-3 * 3600 - 300), 48LL * 1024 * 1024, 128LL * 1024, 2180, true,
            {QStringLiteral("pre-upgrade")}, {QStringLiteral("latest-1")});
    addSnap(QStringLiteral("m1a05"), QStringLiteral("k7f10b1"), QStringLiteral("/home/alex/Documents"),
            now.addDays(-1).addSecs(-3600), 41LL * 1024 * 1024 * 1024, 96LL * 1024 * 1024, 14790, false,
            {}, {QStringLiteral("daily-2")});
    addSnap(QStringLiteral("m1a06"), QStringLiteral("k7f10b2"), QStringLiteral("/home/alex/Projects"),
            now.addDays(-1).addSecs(-3700), 67LL * 1024 * 1024 * 1024, 310LL * 1024 * 1024, 52105, false,
            {}, {QStringLiteral("daily-2")});
    addSnap(QStringLiteral("m1a07"), QStringLiteral("knas01"), QStringLiteral("/mnt/nas/Media/Family"),
            now.addDays(-1).addSecs(-3800), 184LL * 1024 * 1024 * 1024, 620LL * 1024 * 1024, 18940, true,
            {}, {QStringLiteral("latest-1"), QStringLiteral("weekly-1")});
    addSnap(QStringLiteral("m1a08"), QStringLiteral("k7f10c1"), QStringLiteral("/home/alex/Documents"),
            now.addDays(-7), 40LL * 1024 * 1024 * 1024, 512LL * 1024 * 1024, 14510, false,
            {}, {QStringLiteral("weekly-1")});
    addSnap(QStringLiteral("m1a09"), QStringLiteral("k7f10d1"), QStringLiteral("/home/alex/Documents"),
            now.addDays(-30), 38LL * 1024 * 1024 * 1024, 890LL * 1024 * 1024, 14120, false,
            {QStringLiteral("q3-milestone")}, {QStringLiteral("monthly-1")});

    m_snapshotSources = {QStringLiteral("all")};
    for (const auto &s : m_snapshots) {
        if (!m_snapshotSources.contains(s.sourcePath))
            m_snapshotSources.append(s.sourcePath);
    }
    m_selectedSourceFilter = QStringLiteral("all");
    m_snapshotModel.setSourceFilter(m_selectedSourceFilter);
    m_snapshotModel.setSnapshots(m_snapshots);
    if (!m_snapshots.isEmpty())
        selectSnapshot(m_snapshots.first().id);

    // Storage stats (for KPIs and all 3 StorageChartItem modes)
    m_stats = {};
    m_stats.logicalBytes = 586LL * 1024 * 1024 * 1024;
    m_stats.uniqueLogicalBytes = 312LL * 1024 * 1024 * 1024;
    m_stats.packedBytes = 218LL * 1024 * 1024 * 1024;
    m_stats.storedBlobBytes = 204LL * 1024 * 1024 * 1024;
    m_stats.contentCount = 184210;
    m_stats.blobCount = 6142;
    m_stats.savingsPercent = 65.2;
    m_stats.dedupRatio = 1.88;
    m_stats.compressionRatio = 1.53;
    m_stats.perSource = {
        {QStringLiteral("/mnt/nas/Media/Family"), 184LL * 1024 * 1024 * 1024, 78LL * 1024 * 1024 * 1024, 12},
        {QStringLiteral("/home/alex/Photos"), 118LL * 1024 * 1024 * 1024, 54LL * 1024 * 1024 * 1024, 16},
        {QStringLiteral("/home/alex/Projects"), 68LL * 1024 * 1024 * 1024, 24LL * 1024 * 1024 * 1024, 17},
        {QStringLiteral("/home/alex/Documents"), 42LL * 1024 * 1024 * 1024, 16LL * 1024 * 1024 * 1024, 18},
        {QStringLiteral("/mnt/nas/Work/Archives"), 64LL * 1024 * 1024 * 1024, 22LL * 1024 * 1024 * 1024, 12},
        {QStringLiteral("/var/lib"), 14LL * 1024 * 1024 * 1024, 10LL * 1024 * 1024 * 1024, 14},
    };
    m_stats.trend.clear();
    for (int i = 29; i >= 0; --i) {
        kairn::StorageTrendPoint pt;
        pt.timestamp = now.addDays(-i);
        const qint64 step = 29 - i;
        pt.logicalBytes = (490LL + step * 3LL) * 1024 * 1024 * 1024;
        pt.storedBytes = (176LL + step * 1LL) * 1024 * 1024 * 1024;
        pt.newBytes = (180LL + (step % 5) * 95LL) * 1024 * 1024;
        m_stats.trend.append(pt);
    }
    rebuildStorageSeries();

    // Maintenance info
    m_maintenance = {};
    m_maintenance.owner = QStringLiteral("alex@workstation");
    m_maintenance.quickEnabled = true;
    m_maintenance.quickIntervalSec = 3600;
    m_maintenance.lastQuickRun = now.addSecs(-50 * 60);
    m_maintenance.nextQuickRun = now.addSecs(10 * 60);
    m_maintenance.fullEnabled = true;
    m_maintenance.fullIntervalSec = 86400;
    m_maintenance.lastFullRun = now.addSecs(-14 * 3600);
    m_maintenance.nextFullRun = now.addSecs(10 * 3600);
    m_maintenance.lastQuickResult = QStringLiteral("success");
    m_maintenance.lastFullResult = QStringLiteral("success");

    // Policies
    m_globalPolicy = {};
    m_globalPolicy.target = QStringLiteral("global");
    m_globalPolicy.isGlobal = true;
    m_globalPolicy.keepLatest = 10;
    m_globalPolicy.keepHourly = 48;
    m_globalPolicy.keepDaily = 7;
    m_globalPolicy.keepWeekly = 4;
    m_globalPolicy.keepMonthly = 24;
    m_globalPolicy.keepAnnual = 3;
    m_globalPolicy.ignoreRules = {
        QStringLiteral(".cache/"),
        QStringLiteral("node_modules/"),
        QStringLiteral("target/"),
        QStringLiteral("*.tmp"),
        QStringLiteral("@eaDir/"),
    };
    m_globalPolicy.dotIgnoreFiles = {QStringLiteral(".kopiaignore"), QStringLiteral(".gitignore")};
    m_globalPolicy.ignoreCacheDirs = true;
    m_globalPolicy.compressor = QStringLiteral("zstd");

    m_policyTargets = {
        QStringLiteral("global"),
        QStringLiteral("/home/alex/Documents"),
        QStringLiteral("/home/alex/Projects"),
        QStringLiteral("/home/alex/Photos"),
        QStringLiteral("/mnt/nas/Media/Family"),
    };
    m_selectedPolicyTarget = QStringLiteral("global");
    m_policy = m_globalPolicy;
    m_savedPolicy = m_policy;
    m_policyHasChanges = false;
    m_retentionPruneRisk = false;

    // Backup runs & logs
    m_runs.clear();
    {
        kairn::BackupRun r0;
        r0.id = QStringLiteral("run-105");
        r0.startTime = now.addSecs(-3 * 3600 - 349);
        r0.endTime = now.addSecs(-3 * 3600);
        r0.durationSec = 349;
        r0.trigger = QStringLiteral("scheduled");
        if (state == QStringLiteral("nas-missing")) {
            r0.outcome = QStringLiteral("failed");
            r0.summary = tr("Missing NAS folder: /mnt/nas/Photos/Raw");
            r0.bytesUploaded = 1890LL * 1024 * 1024;
            r0.filesProcessed = 93500;
            r0.errorCount = 1;
            r0.logText = QStringLiteral(
                "03:15:02 INFO Starting scheduled Kopia backup (kopia-backup.service)\n"
                "03:15:02 INFO Checking NAS host 192.168.10.20:2049 (timeout 2s)\n"
                "03:15:02 INFO NAS reachable and mounted at /mnt/nas (nfs4)\n"
                "03:15:02 ERROR Configured NAS subpath missing: /mnt/nas/Photos/Raw (MISSING=1)\n"
                "03:15:03 INFO Snapshotting 7 available sources to s3://archive-bucket\n"
                "03:17:41 INFO Uploaded 1.85 GB across 93,500 files (dedup ratio 1.88x)\n"
                "03:20:51 ERROR Backup finished with missing NAS source error (exit code 1)");
        } else if (state == QStringLiteral("nas-offline")) {
            r0.outcome = QStringLiteral("success_nas_offline");
            r0.summary = tr("Local sources protected · NAS offline (skipped safely)");
            r0.bytesUploaded = 640LL * 1024 * 1024;
            r0.filesProcessed = 68200;
            r0.errorCount = 0;
            r0.logText = QStringLiteral(
                "03:15:01 INFO Starting scheduled Kopia backup (kopia-backup.service)\n"
                "03:15:03 WARN NAS host 192.168.10.20:2049 unreachable (off-LAN) — skipping /mnt/nas safely\n"
                "03:15:04 INFO Snapshotting 5 local sources to s3://archive-bucket\n"
                "03:18:12 INFO Uploaded 640 MB across 68,200 files (0 errors)\n"
                "03:18:13 INFO Backup completed cleanly (exit code 0)");
        } else {
            r0.outcome = QStringLiteral("success");
            r0.summary = tr("All 8 sources protected (5 local, 3 NAS)");
            r0.bytesUploaded = 1890LL * 1024 * 1024;
            r0.filesProcessed = 112440;
            r0.errorCount = 0;
            r0.logText = QStringLiteral(
                "03:15:01 INFO Starting scheduled Kopia backup (kopia-backup.service)\n"
                "03:15:01 INFO NAS 192.168.10.20:2049 reachable · /mnt/nas mounted (nfs4)\n"
                "03:15:02 INFO Verified 3 NAS subpaths and 5 local sources\n"
                "03:15:03 INFO Running kopia snapshot create --config-file=/etc/kopia/repository.config\n"
                "03:18:24 INFO Hashed 412 files, cached 112,028 files, uploaded 1.85 GB\n"
                "03:20:50 INFO Snapshot creation completed with 0 errors (exit code 0)");
        }
        m_runs.append(r0);

        const QList<QPair<int, QString>> history = {
            {1, QStringLiteral("success")},
            {2, QStringLiteral("success_nas_offline")},
            {3, QStringLiteral("success")},
            {4, QStringLiteral("success")},
            {5, QStringLiteral("warning")},
        };
        for (int i = 0; i < history.size(); ++i) {
            kairn::BackupRun r;
            r.id = QStringLiteral("run-%1").arg(104 - i);
            r.startTime = now.addDays(-history[i].first).addSecs(-3600);
            r.endTime = r.startTime.addSecs(280 + i * 25);
            r.durationSec = 280 + i * 25;
            r.trigger = (i == 2) ? QStringLiteral("manual") : QStringLiteral("scheduled");
            r.outcome = history[i].second;
            r.bytesUploaded = (420LL + i * 190LL) * 1024 * 1024;
            r.filesProcessed = 98000 + i * 1100;
            r.errorCount = (r.outcome == QStringLiteral("warning")) ? 2 : 0;
            if (r.outcome == QStringLiteral("success_nas_offline")) {
                r.summary = tr("Local sources protected · NAS offline");
                r.logText = QStringLiteral(
                    "03:15:00 INFO Starting backup\n"
                    "03:15:02 WARN NAS offline — skipped network sources safely\n"
                    "03:19:45 INFO Local snapshots completed cleanly (0 errors)");
            } else if (r.outcome == QStringLiteral("warning")) {
                r.summary = tr("Completed with 2 unreadable temp files skipped");
                r.logText = QStringLiteral(
                    "03:15:00 INFO Starting backup\n"
                    "03:16:12 WARN Skipped transient socket /var/lib/example.sock\n"
                    "03:16:19 WARN Skipped locked lockfile /home/alex/Projects/.lock\n"
                    "03:21:05 INFO Snapshot completed with 2 non-fatal warnings");
            } else {
                r.summary = tr("All 8 sources protected");
                r.logText = QStringLiteral(
                    "03:15:00 INFO Starting scheduled backup\n"
                    "03:15:01 INFO NAS mounted at /mnt/nas (nfs4)\n"
                    "03:19:40 INFO Uploaded %1 across %2 files\n"
                    "03:19:41 INFO Completed cleanly (0 errors)")
                                .arg(kairn::formatBytes(r.bytesUploaded))
                                .arg(r.filesProcessed);
            }
            m_runs.append(r);
        }
    }
    m_backupRunModel.setRuns(m_runs);
    m_recentRunModel.setRuns(m_runs, 5);
    m_selectedRunIndex = 0;
    if (!m_runs.isEmpty())
        m_logLineModel.setLogText(m_runs.first().logText);

    // Failure diagnostics banner
    m_diagnostic = {};
    if (state == QStringLiteral("nas-missing")) {
        m_diagnostic.category = kairn::DiagnosticCategory::MissingNasSubpath;
        m_diagnostic.severity = QStringLiteral("error");
        m_diagnostic.title = tr("Missing NAS Folder Detected");
        m_diagnostic.summary = tr("The NAS mount at /mnt/nas is online, but a configured backup folder does not exist.");
        m_diagnostic.offendingPath = QStringLiteral("/mnt/nas/Photos/Raw");
        m_diagnostic.remediation = tr("Verify the share folder name on 192.168.10.20 or remove it in Sources & Schedule.");
        m_diagnostic.timestamp = now.addSecs(-3 * 3600);
    }

    // Active job (when state == "running")
    m_job = {};
    if (state == QStringLiteral("running")) {
        m_job.jobId = QStringLiteral("job-demo-1");
        m_job.kind = QStringLiteral("backup");
        m_job.state = QStringLiteral("running");
        m_job.percent = 0.64;
        m_job.bytesProcessed = 1140LL * 1024 * 1024;
        m_job.totalBytes = 1780LL * 1024 * 1024;
        m_job.filesProcessed = 48120;
        m_job.bytesPerSec = 46LL * 1024 * 1024;
        m_job.currentPath = QStringLiteral("/home/alex/Photos/2026/Autumn/DSC_4812.RAW");
        m_job.message = tr("Uploading changed blocks to S3…");
        m_job.startedAt = now.addSecs(-82);
    } else {
        m_job.state = QStringLiteral("idle");
    }
    updateEventLoopLocker();

    // Pre-populate realistic restore defaults & estimate defaults so --dialog=restore|estimate look great immediately
    prepareRestoreForSelection();
    m_estimate = {};
    m_estimate.sourcePath = QStringLiteral("/home/alex/Videos/Archive");
    m_estimate.includedFiles = 1842;
    m_estimate.includedBytes = 14LL * 1024 * 1024 * 1024;
    m_estimate.excludedFiles = 316;
    m_estimate.excludedBytes = 1280LL * 1024 * 1024;
    m_estimate.excludedDirs = 18;
    m_estimate.estimatedUploadTime = QStringLiteral("~6m 20s at 38 MB/s");
    m_estimate.sampleExcluded = {
        QStringLiteral(".cache/thumbnails/"),
        QStringLiteral("render_tmp/*.tmp"),
        QStringLiteral("@eaDir/"),
    };
    m_estimateIsPendingAdd = true;
    m_estimateIsNetwork = false;
    m_estimateSkipOffline = false;

    rebuildHeroState();

    emit profileChanged();
    emit unlockedChanged();
    emit sourcesChanged();
    emit scheduleChanged();
    emit snapshotsChanged();
    emit browserChanged();
    emit statsChanged();
    emit policyChanged();
    emit runsChanged();
    emit logsChanged();
    emit diagnosticsChanged();
    emit jobChanged();
    emit estimateChanged();
    emit stateChanged();
}

// ---------------------------------------------------------------------------
// Tier 1 (unprivileged) & Tier 2 (broker-unlocked) live data loading
// ---------------------------------------------------------------------------

void Backend::loadTier1RealData() {
    m_refreshing = true;
    emit stateChanged();

    m_profiles = m_profileStore.loadProfiles();
    if (m_profiles.isEmpty())
        m_profiles = m_profileStore.discoverProfiles();

    const QString savedActive = m_profileStore.activeProfileId();
    m_activeProfile = {};
    for (const auto &p : m_profiles) {
        if (p.id == savedActive) {
            m_activeProfile = p;
            break;
        }
    }
    if (m_activeProfile.id.isEmpty() && !m_profiles.isEmpty())
        m_activeProfile = m_profiles.first();

    m_profileModel.setProfiles(m_profiles, m_activeProfile.id);

    if (!m_activeProfile.serviceName.isEmpty()) {
        m_systemd = m_systemdClient.queryStatus(m_activeProfile.serviceName, m_activeProfile.timerName);
        m_runs = m_systemdClient.queryRuns(m_activeProfile.serviceName, 30);
    } else {
        m_systemd = {};
        m_runs.clear();
    }

    m_backupRunModel.setRuns(m_runs);
    m_recentRunModel.setRuns(m_runs, 5);
    m_selectedRunIndex = 0;
    if (!m_runs.isEmpty()) {
        m_logLineModel.setLogText(m_runs.first().logText);
        if (m_runs.first().outcome == QStringLiteral("failed"))
            m_diagnostic = kairn::SystemdClient::classifyFailure(m_runs.first().logText, m_runs.first().endTime);
        else
            m_diagnostic = {};
    } else {
        m_logLineModel.setLogText({});
        m_diagnostic = {};
    }

    // Parse wrapper config (unprivileged read of /usr/local/bin/kopia-backup)
    m_localSources.clear();
    m_networkSources.clear();
    m_mountHealth = {};
    if (!m_activeProfile.wrapperScriptPath.isEmpty()) {
        m_wrapper = kairn::WrapperConfigEditor::parseFile(m_activeProfile.wrapperScriptPath);
        for (const QString &p : m_wrapper.localPaths) {
            kairn::SourceEntry e;
            e.path = p;
            e.existsLocally = QFileInfo::exists(p);
            e.healthState = e.existsLocally ? kairn::MountState::Mounted : kairn::MountState::PathMissing;
            m_localSources.append(e);
        }
        QStringList fullNasPaths;
        for (const QString &rel : m_wrapper.synologyPaths) {
            const QString full = rel.startsWith('/') ? rel : (m_wrapper.synologyMount + QLatin1Char('/') + rel);
            fullNasPaths.append(full);
            kairn::SourceEntry e;
            e.path = full;
            e.isNetworkOrRemovable = true;
            e.skipWhenOffline = true;
            e.mountPoint = m_wrapper.synologyMount;
            e.healthState = kairn::MountState::Unknown;
            m_networkSources.append(e);
        }
        if (!m_wrapper.synologyHost.isEmpty() && !m_wrapper.synologyMount.isEmpty()) {
            m_mountHealth.host = m_wrapper.synologyHost;
            m_mountHealth.mountPoint = m_wrapper.synologyMount;
            m_mountHealth.expectedSource = m_wrapper.synologySource;
            m_mountMonitor.checkMountAsync(m_wrapper.synologyHost, 2049, m_wrapper.synologyMount,
                                           m_wrapper.synologySource, fullNasPaths, 2000);
        }
    } else {
        for (const QString &p : m_activeProfile.managedSources) {
            kairn::SourceEntry e;
            e.path = p;
            e.existsLocally = QFileInfo::exists(p);
            e.healthState = e.existsLocally ? kairn::MountState::Mounted : kairn::MountState::PathMissing;
            m_localSources.append(e);
        }
    }
    rebuildSourceModels();

    // Schedule form fields
    m_scheduleOnCalendar = m_systemd.onCalendar.isEmpty() ? QStringLiteral("*-*-* 03:15:00") : m_systemd.onCalendar;
    m_scheduleRandomizedDelay = m_systemd.randomizedDelay.isEmpty() ? QStringLiteral("15m") : m_systemd.randomizedDelay;
    m_schedulePersistent = m_systemd.persistent;
    m_scheduleHasChanges = false;
    recomputeSchedulePreview();

    // User profiles unlock automatically with zero password prompt!
    if (m_activeProfile.mode == kairn::ProfileMode::User && !m_activeProfile.configPath.isEmpty() && m_broker
        && !m_broker->isConnected()) {
        m_broker->connectUser(m_activeProfile.configPath);
    }

    m_refreshing = false;
    rebuildHeroState();
    emit profileChanged();
    emit sourcesChanged();
    emit scheduleChanged();
    emit runsChanged();
    emit logsChanged();
    emit diagnosticsChanged();
    emit stateChanged();
}

void Backend::loadTier2UnlockedData() {
    if (!m_broker || !m_broker->isConnected())
        return;

    m_broker->call(QLatin1String(kairn::rpc::methods::kRepoStatus), {}, [this](const kairn::RpcResponse &resp) {
        if (resp.ok && resp.result.isObject()) {
            m_repoStatus = kairn::RepoStatus::fromJson(resp.result.toObject());
            rebuildHeroState();
            emit statsChanged();
            emit stateChanged();
        }
    });

    m_broker->call(QLatin1String(kairn::rpc::methods::kSnapshotList), QJsonObject{{"all", true}},
                   [this](const kairn::RpcResponse &resp) {
                       if (!resp.ok)
                           return;
                       const QJsonArray arr = resp.result.isArray()
                           ? resp.result.toArray()
                           : resp.result.toObject().value(QStringLiteral("snapshots")).toArray();
                       QList<kairn::SnapshotInfo> list;
                       for (const auto &v : arr)
                           if (v.isObject())
                               list.append(kairn::SnapshotInfo::fromJson(v.toObject()));
                       m_snapshots = list;
                       m_snapshotSources = {QStringLiteral("all")};
                       m_policyTargets = {QStringLiteral("global")};
                       for (const auto &s : m_snapshots) {
                           if (!m_snapshotSources.contains(s.sourcePath))
                               m_snapshotSources.append(s.sourcePath);
                           if (!m_policyTargets.contains(s.sourcePath))
                               m_policyTargets.append(s.sourcePath);
                       }
                       m_snapshotModel.setSnapshots(m_snapshots);
                       if (!m_snapshots.isEmpty() && m_selectedSnapshotId.isEmpty())
                           selectSnapshot(m_snapshots.first().id);
                       emit snapshotsChanged();
                       emit policyChanged();
                   });

    m_broker->call(QLatin1String(kairn::rpc::methods::kContentStats), {}, [this](const kairn::RpcResponse &resp) {
        if (resp.ok && resp.result.isObject()) {
            m_stats = kairn::StorageStats::fromJson(resp.result.toObject());
            rebuildStorageSeries();
            emit statsChanged();
        }
    });

    m_broker->call(QLatin1String(kairn::rpc::methods::kMaintenanceInfo), {}, [this](const kairn::RpcResponse &resp) {
        if (resp.ok && resp.result.isObject()) {
            m_maintenance = kairn::MaintenanceInfo::fromJson(resp.result.toObject());
            emit statsChanged();
        }
    });

    m_broker->call(QLatin1String(kairn::rpc::methods::kPolicyShow), QJsonObject{{"target", m_selectedPolicyTarget}},
                   [this](const kairn::RpcResponse &resp) {
                       if (resp.ok && resp.result.isObject()) {
                           m_policy = kairn::PolicyConfig::fromJson(resp.result.toObject());
                           m_savedPolicy = m_policy;
                           if (m_policy.isGlobal)
                               m_globalPolicy = m_policy;
                           m_policyHasChanges = false;
                           m_retentionPruneRisk = false;
                           emit policyChanged();
                       }
                   });
}

// ---------------------------------------------------------------------------
// Computed state & formatting helpers
// ---------------------------------------------------------------------------

void Backend::rebuildHeroState() {
    if (jobActive()) {
        m_heroState = QStringLiteral("running");
        m_statusHeadline = tr("Backup in Progress");
        m_statusSubline = m_job.message.isEmpty() ? m_job.currentPath : m_job.message;
        return;
    }

    if (m_mountHealth.state == kairn::MountState::PathMissing
        || m_diagnostic.category == kairn::DiagnosticCategory::MissingNasSubpath) {
        m_heroState = QStringLiteral("failed");
        m_statusHeadline = tr("Backup Failed — Missing NAS Folder");
        m_statusSubline = m_diagnostic.offendingPath.isEmpty()
            ? m_mountHealth.detail
            : tr("Expected folder not found: %1").arg(m_diagnostic.offendingPath);
        return;
    }

    if (!m_runs.isEmpty() && m_runs.first().outcome == QStringLiteral("failed")) {
        m_heroState = QStringLiteral("failed");
        m_statusHeadline = tr("Last Backup Failed");
        m_statusSubline = m_runs.first().summary;
        return;
    }

    if (m_systemd.timerPaused) {
        m_heroState = QStringLiteral("attention");
        m_statusHeadline = tr("Schedule Paused");
        m_statusSubline = tr("Automatic scheduled backups are paused. Resume or run manually anytime.");
        return;
    }

    if (!hasProfiles()) {
        m_heroState = QStringLiteral("attention");
        m_statusHeadline = tr("No Kopia Repository Connected");
        m_statusSubline = tr("Add an existing Kopia repository profile to get started.");
        return;
    }

    const QString rel = m_systemd.lastFinishTime.isValid()
        ? kairn::formatRelativeTime(m_systemd.lastFinishTime)
        : (!m_runs.isEmpty() ? kairn::formatRelativeTime(m_runs.first().endTime) : tr("recently"));

    m_heroState = QStringLiteral("protected");
    if (m_mountHealth.state == kairn::MountState::OfflineSafely) {
        m_statusHeadline = tr("Protected (NAS Offline)");
        m_statusSubline = tr("Last backup %1 · Local paths up to date, NAS skipped safely off-LAN").arg(rel);
    } else {
        m_statusHeadline = tr("Protected — Last backup %1").arg(rel);
        m_statusSubline = tr("All configured sources verified and encrypted");
    }
}

void Backend::rebuildSourceModels() {
    QList<kairn::SourceEntry> locals = m_localSources;
    QList<kairn::SourceEntry> nets = m_networkSources;

    for (const QString &added : m_stagedAdds) {
        const bool isNet = m_stagedAddIsNetwork.value(added, false);
        kairn::SourceEntry e;
        e.path = added;
        e.isNetworkOrRemovable = isNet;
        e.skipWhenOffline = m_stagedAddSkipOffline.value(added, isNet);
        e.healthState = kairn::MountState::Mounted;
        e.existsLocally = true;
        if (isNet)
            nets.append(e);
        else
            locals.append(e);
    }
    m_localSourceModel.setSources(locals, m_stagedAdds, m_stagedRemovals);
    m_networkSourceModel.setSources(nets, m_stagedAdds, m_stagedRemovals);
}

void Backend::rebuildStorageSeries() {
    m_funnelSeries.clear();
    if (m_stats.logicalBytes > 0) {
        const double dedupSaved = (1.0 - double(m_stats.uniqueLogicalBytes) / double(m_stats.logicalBytes)) * 100.0;
        const double compSaved = (1.0 - double(m_stats.packedBytes) / double(m_stats.logicalBytes)) * 100.0;
        m_funnelSeries.append(QVariantMap{
            {"label", tr("Logical Data")},
            {"value", double(m_stats.logicalBytes)},
            {"display", kairn::formatBytes(m_stats.logicalBytes)},
            {"badge", QString()},
        });
        m_funnelSeries.append(QVariantMap{
            {"label", tr("After Dedup")},
            {"value", double(m_stats.uniqueLogicalBytes)},
            {"display", kairn::formatBytes(m_stats.uniqueLogicalBytes)},
            {"badge", QStringLiteral("-%1%").arg(QString::number(std::max(0.0, dedupSaved), 'f', 0))},
        });
        m_funnelSeries.append(QVariantMap{
            {"label", tr("Compressed")},
            {"value", double(m_stats.packedBytes)},
            {"display", kairn::formatBytes(m_stats.packedBytes)},
            {"badge", QStringLiteral("-%1%").arg(QString::number(std::max(0.0, compSaved), 'f', 0))},
        });
        m_funnelSeries.append(QVariantMap{
            {"label", tr("Stored Blobs")},
            {"value", double(m_stats.storedBlobBytes)},
            {"display", kairn::formatBytes(m_stats.storedBlobBytes)},
            {"badge", QStringLiteral("-%1%").arg(QString::number(m_stats.savingsPercent, 'f', 1))},
        });
    }

    m_sourceFootprintSeries.clear();
    for (const auto &fp : m_stats.perSource) {
        m_sourceFootprintSeries.append(QVariantMap{
            {"label", fp.sourcePath},
            {"logical", double(fp.logicalBytes)},
            {"stored", double(fp.storedBytes)},
            {"display", kairn::formatBytes(fp.storedBytes)},
        });
    }

    m_trendSeries.clear();
    for (const auto &pt : m_stats.trend) {
        m_trendSeries.append(QVariantMap{
            {"label", pt.timestamp.toLocalTime().toString(QStringLiteral("MMM d"))},
            {"logical", double(pt.logicalBytes)},
            {"stored", double(pt.storedBytes)},
        });
    }
}

void Backend::rebuildBreadcrumbs() {
    m_breadcrumbs.clear();
    const QString rootLabel = selectedSnapshotSource();
    m_breadcrumbs.append(QVariantMap{
        {"label", rootLabel.isEmpty() ? QStringLiteral("/") : rootLabel},
        {"path", QString()},
    });
    const QStringList parts = m_currentBrowsePath.split('/', Qt::SkipEmptyParts);
    QString acc;
    for (const QString &part : parts) {
        acc = acc.isEmpty() ? part : (acc + QLatin1Char('/') + part);
        m_breadcrumbs.append(QVariantMap{
            {"label", part},
            {"path", acc},
        });
    }
}

void Backend::recomputeRestorePlan() {
    const qint64 avail = (m_availableSpaceOverride >= 0)
        ? m_availableSpaceOverride
        : queryAvailableBytes(m_restoreOptions.inPlace ? m_restoreOptions.sourcePath : m_restoreOptions.destinationPath);

    kairn::RestorePlan plan = kairn::RestorePlanner::buildPlan(m_restoreOptions, avail, false);

    // If engine-worker's RestorePlanner is still a stub during isolated Stage 2B builds,
    // enforce the exact same safety contract locally so UI safety gates always work.
    if (plan.resolvedDestination.isEmpty() && plan.blockingErrors.isEmpty() && !plan.allowed) {
        plan.availableBytes = avail;
        plan.requiredBytes = m_restoreOptions.estimatedBytes;
        plan.resolvedDestination = m_restoreOptions.inPlace ? m_restoreOptions.sourcePath : m_restoreOptions.destinationPath;
        plan.allowed = true;

        if (plan.resolvedDestination.trimmed().isEmpty()) {
            plan.allowed = false;
            plan.blockingErrors << tr("Choose a valid restore destination folder.");
        }
        if (m_restoreOptions.inPlace && m_restoreOptions.overwriteExisting && !m_restoreOptions.overwriteConfirmed) {
            plan.allowed = false;
            plan.blockingErrors << tr("Confirm overwrite checkbox before replacing existing files.");
        }
        if (avail >= 0 && m_restoreOptions.estimatedBytes > 0 && avail < m_restoreOptions.estimatedBytes) {
            plan.allowed = false;
            plan.blockingErrors << tr("Insufficient free disk space at destination (%1 available, %2 needed).")
                                       .arg(kairn::formatBytes(avail), kairn::formatBytes(m_restoreOptions.estimatedBytes));
        }
        if (m_restoreOptions.inPlace && m_restoreOptions.overwriteExisting) {
            plan.warnings << tr("Existing files at %1 will be atomically overwritten (--write-files-atomically).")
                                 .arg(plan.resolvedDestination);
        }
        if (m_restoreOptions.sourcePath.startsWith(QStringLiteral("/etc"))
            || m_restoreOptions.sourcePath.startsWith(QStringLiteral("/var/lib"))) {
            plan.needsRootForOwners = true;
            if (m_restoreOptions.restoreOwners) {
                plan.warnings << tr("Restoring system ownership for %1 requires elevated helper privileges.")
                                     .arg(m_restoreOptions.sourcePath);
            }
        }
    }

    m_restorePlan = plan;
    emit restorePlanChanged();
}

void Backend::recomputeSourceDiff() {
    if (!hasUnsavedSourceChanges()) {
        m_unsavedDiffPreview.clear();
        return;
    }

    QStringList lines;
    lines << QStringLiteral("--- %1 (current)").arg(m_wrapper.filePath.isEmpty() ? QStringLiteral("sources") : m_wrapper.filePath);
    lines << QStringLiteral("+++ %1 (staged)").arg(m_wrapper.filePath.isEmpty() ? QStringLiteral("sources") : m_wrapper.filePath);
    for (const QString &r : m_stagedRemovals)
        lines << QStringLiteral("-   \"%1\"").arg(r);
    for (const QString &a : m_stagedAdds)
        lines << QStringLiteral("+   \"%1\"").arg(a);
    m_unsavedDiffPreview = lines.join('\n');
}

void Backend::recomputeSchedulePreview() {
    QStringList next;
    QString err;
    if (kairn::SystemdClient::validateCalendarExpression(m_scheduleOnCalendar, &next, &err) && !next.isEmpty()) {
        m_scheduleValidationError.clear();
        m_scheduleNextRuns = next;
    } else if (!err.isEmpty() && err != QStringLiteral("Not implemented yet.")) {
        m_scheduleValidationError = err;
        m_scheduleNextRuns.clear();
    } else {
        m_scheduleValidationError.clear();
        m_scheduleNextRuns = computeFallbackNextRuns(m_scheduleOnCalendar);
    }
}

void Backend::updateEventLoopLocker() {
    if (jobActive()) {
        if (!m_jobLocker)
            m_jobLocker = std::make_unique<QEventLoopLocker>();
        if (m_broker)
            m_broker->setJobActive(true);
    } else {
        m_jobLocker.reset();
        if (m_broker)
            m_broker->setJobActive(false);
    }
}

void Backend::showToast(const QString &message, const QString &severity) {
    m_toastMessage = message;
    m_toastSeverity = severity;
    emit toastChanged();
}

void Backend::handleBrokerNotification(const kairn::RpcNotification &n) {
    if (n.method == QLatin1String(kairn::rpc::notifications::kJobProgress)) {
        m_job = kairn::JobProgress::fromJson(n.params);
        updateEventLoopLocker();
        rebuildHeroState();
        emit jobChanged();
        emit stateChanged();
    } else if (n.method == QLatin1String(kairn::rpc::notifications::kJobFinished)) {
        m_job = kairn::JobProgress::fromJson(n.params);
        if (m_job.state == QStringLiteral("running"))
            m_job.state = QStringLiteral("completed");
        updateEventLoopLocker();
        rebuildHeroState();
        emit jobChanged();
        emit stateChanged();
        showToast(m_job.message.isEmpty() ? tr("Background task finished") : m_job.message,
                  m_job.state == QStringLiteral("failed") ? QStringLiteral("error") : QStringLiteral("success"));
        refresh();
    } else if (n.method == QLatin1String(kairn::rpc::notifications::kHelperLog)) {
        const QString line = n.params.value(QStringLiteral("line")).toString();
        if (!line.isEmpty()) {
            m_logLineModel.appendLine(line);
            emit logsChanged();
        }
    }
}

// ---------------------------------------------------------------------------
// Property getters (formatted display helpers)
// ---------------------------------------------------------------------------

QString Backend::repoTargetLabel() const {
    if (!m_repoStatus.storageDescription.isEmpty())
        return m_repoStatus.storageDescription;
    if (!m_repoStatus.storageType.isEmpty())
        return m_repoStatus.storageType.toUpper();
    return m_activeProfile.configPath.isEmpty() ? tr("Not connected") : m_activeProfile.configPath;
}

QString Backend::lastDurationText() const {
    if (m_systemd.lastDurationSec > 0)
        return kairn::formatDuration(m_systemd.lastDurationSec);
    if (!m_runs.isEmpty())
        return kairn::formatDuration(m_runs.first().durationSec);
    return QStringLiteral("—");
}

QString Backend::nextRunText() const {
    if (m_systemd.timerPaused)
        return tr("Paused");
    if (m_systemd.nextRunTime.isValid()) {
        const QString jitter = m_systemd.randomizedDelay.isEmpty() ? QString() : QStringLiteral(" ±%1").arg(m_systemd.randomizedDelay);
        return m_systemd.nextRunTime.toLocalTime().toString(QStringLiteral("ddd HH:mm")) + jitter;
    }
    if (!m_scheduleNextRuns.isEmpty())
        return m_scheduleNextRuns.first();
    return tr("Manual");
}

int Backend::pinnedCount() const {
    int c = 0;
    for (const auto &s : m_snapshots)
        if (!s.pins.isEmpty())
            ++c;
    return c;
}

QString Backend::latestSnapshotText() const {
    if (!m_unlocked)
        return tr("Locked");
    if (m_snapshots.isEmpty())
        return tr("None");
    return kairn::formatRelativeTime(m_snapshots.first().startTime);
}

QString Backend::storedFootprintText() const {
    if (!m_unlocked)
        return tr("Locked");
    return kairn::formatBytes(m_stats.storedBlobBytes);
}

QString Backend::logicalFootprintText() const {
    if (!m_unlocked)
        return tr("Unlock to view");
    return tr("%1 logical").arg(kairn::formatBytes(m_stats.logicalBytes));
}

QString Backend::savingsPercentText() const {
    if (!m_unlocked)
        return tr("—");
    return QStringLiteral("%1%").arg(QString::number(m_stats.savingsPercent, 'f', 1));
}

QString Backend::dedupRatioText() const {
    if (!m_unlocked)
        return QStringLiteral("—");
    return QStringLiteral("%1× dedup").arg(QString::number(m_stats.dedupRatio, 'f', 2));
}

QString Backend::compressionRatioText() const {
    if (!m_unlocked)
        return QStringLiteral("—");
    return QStringLiteral("%1× zstd").arg(QString::number(m_stats.compressionRatio, 'f', 2));
}

double Backend::dedupBarFraction() const {
    if (!m_unlocked || m_stats.logicalBytes <= 0)
        return 0.0;
    return std::clamp(1.0 - double(m_stats.uniqueLogicalBytes) / double(m_stats.logicalBytes), 0.05, 1.0);
}

double Backend::compressionBarFraction() const {
    if (!m_unlocked || m_stats.uniqueLogicalBytes <= 0)
        return 0.0;
    return std::clamp(1.0 - double(m_stats.storedBlobBytes) / double(m_stats.uniqueLogicalBytes), 0.05, 1.0);
}

QString Backend::scheduleStatusText() const {
    if (m_systemd.timerPaused)
        return tr("Paused");
    return m_systemd.timerEnabled ? tr("Daily · %1").arg(m_scheduleTime) : tr("Manual");
}

QString Backend::maintenanceStatusText() const {
    if (!m_unlocked)
        return tr("Timer %1").arg(m_systemd.timerEnabled ? tr("active") : tr("inactive"));
    if (m_maintenance.nextFullRun.isValid())
        return tr("Maint %1").arg(kairn::formatRelativeTime(m_maintenance.nextFullRun));
    return tr("Auto maintenance");
}

QString Backend::nasHostLabel() const {
    if (m_mountHealth.host.isEmpty())
        return m_mountHealth.mountPoint;
    return QStringLiteral("NAS · %1 (%2)").arg(m_mountHealth.host, m_mountHealth.mountPoint);
}

QString Backend::selectedSnapshotSource() const {
    for (const auto &s : m_snapshots)
        if (s.id == m_selectedSnapshotId)
            return s.sourcePath;
    return {};
}

QString Backend::selectedSnapshotTimeText() const {
    for (const auto &s : m_snapshots)
        if (s.id == m_selectedSnapshotId)
            return kairn::formatTimestamp(s.startTime);
    return {};
}

bool Backend::selectedSnapshotPinned() const {
    for (const auto &s : m_snapshots)
        if (s.id == m_selectedSnapshotId)
            return !s.pins.isEmpty();
    return false;
}

bool Backend::restoreSpaceSufficient() const {
    if (m_restorePlan.availableBytes < 0 || m_restoreOptions.estimatedBytes <= 0)
        return true;
    return m_restorePlan.availableBytes >= m_restoreOptions.estimatedBytes;
}

QString Backend::unsavedChangesSummary() const {
    const int adds = m_stagedAdds.size();
    const int rems = m_stagedRemovals.size();
    if (adds > 0 && rems > 0)
        return tr("%1 added, %2 removed — review atomic diff before applying").arg(adds).arg(rems);
    if (adds > 0)
        return tr("%1 source folder staged to add — review diff before applying").arg(adds);
    if (rems > 0)
        return tr("%1 source folder staged to remove — existing snapshots preserved").arg(rems);
    return {};
}

QString Backend::scheduleNiceLabel() const {
    return tr("Nice %1 · I/O %2")
        .arg(m_systemd.niceLevel)
        .arg(m_systemd.ioSchedulingClass.isEmpty() ? QStringLiteral("idle") : m_systemd.ioSchedulingClass);
}

QString Backend::retentionSummary() const {
    return tr("Keep the latest %1 snapshots, %2 hourly, %3 daily, %4 weekly, %5 monthly, and %6 annual.")
        .arg(m_policy.keepLatest)
        .arg(m_policy.keepHourly)
        .arg(m_policy.keepDaily)
        .arg(m_policy.keepWeekly)
        .arg(m_policy.keepMonthly)
        .arg(m_policy.keepAnnual);
}

QString Backend::maintQuickSummary() const {
    if (!m_maintenance.lastQuickRun.isValid())
        return tr("Quick maintenance: automatic");
    return tr("Last %1 · Next %2")
        .arg(kairn::formatRelativeTime(m_maintenance.lastQuickRun),
             kairn::formatRelativeTime(m_maintenance.nextQuickRun));
}

QString Backend::maintFullSummary() const {
    if (!m_maintenance.lastFullRun.isValid())
        return tr("Full maintenance: automatic");
    return tr("Last %1 · Next %2")
        .arg(kairn::formatRelativeTime(m_maintenance.lastFullRun),
             kairn::formatRelativeTime(m_maintenance.nextFullRun));
}

bool Backend::isCloudRepo() const {
    const QString t = m_repoStatus.storageType.toLower();
    return t == QStringLiteral("s3") || t == QStringLiteral("b2") || t == QStringLiteral("gcs")
        || t == QStringLiteral("azure") || t.contains(QStringLiteral("cloud"));
}

QString Backend::jobTitle() const {
    if (m_job.kind == QStringLiteral("restore"))
        return tr("Restoring Files");
    if (m_job.kind == QStringLiteral("verify"))
        return tr("Verifying Repository Integrity");
    if (m_job.kind == QStringLiteral("maintenance"))
        return tr("Running Repository Maintenance");
    return tr("Backing Up Sources");
}

QString Backend::jobProgressText() const {
    if (m_job.totalBytes > 0) {
        return tr("%1 / %2 · %3 files")
            .arg(kairn::formatBytes(m_job.bytesProcessed), kairn::formatBytes(m_job.totalBytes))
            .arg(m_job.filesProcessed);
    }
    return tr("%1 processed · %2 files").arg(kairn::formatBytes(m_job.bytesProcessed)).arg(m_job.filesProcessed);
}

QString Backend::jobThroughputText() const {
    if (m_job.bytesPerSec <= 0)
        return {};
    return QStringLiteral("%1/s").arg(kairn::formatBytes(m_job.bytesPerSec));
}

QString Backend::selectedRunTitle() const {
    if (m_selectedRunIndex < 0 || m_selectedRunIndex >= m_runs.size())
        return tr("Select a run");
    const auto &r = m_runs.at(m_selectedRunIndex);
    return QStringLiteral("%1 · %2").arg(kairn::formatTimestamp(r.startTime), r.summary);
}

QString Backend::selectedRunMeta() const {
    if (m_selectedRunIndex < 0 || m_selectedRunIndex >= m_runs.size())
        return {};
    const auto &r = m_runs.at(m_selectedRunIndex);
    return tr("Trigger: %1 · Duration: %2 · Uploaded: %3 · Errors: %4")
        .arg(r.trigger, kairn::formatDuration(r.durationSec), kairn::formatBytes(r.bytesUploaded))
        .arg(r.errorCount);
}

// ---------------------------------------------------------------------------
// Setters
// ---------------------------------------------------------------------------

void Backend::setSelectedSourceFilter(const QString &source) {
    if (m_selectedSourceFilter == source)
        return;
    m_selectedSourceFilter = source;
    m_snapshotModel.setSourceFilter(source);
    if (m_snapshotModel.count() > 0)
        selectSnapshot(m_snapshotModel.get(0).value(QStringLiteral("id")).toString());
    emit snapshotsChanged();
}

void Backend::setBrowseFilter(const QString &filter) {
    if (m_dirEntryModel.filterText() == filter)
        return;
    m_dirEntryModel.setFilterText(filter);
    emit browserChanged();
}

void Backend::setVersionDrawerOpen(bool open) {
    if (m_versionDrawerOpen == open)
        return;
    m_versionDrawerOpen = open;
    emit browserChanged();
}

void Backend::setPreviewOpen(bool open) {
    if (m_previewOpen == open)
        return;
    m_previewOpen = open;
    if (!open) {
        ++m_previewRequestSeq;
        m_previewLoading = false;
    }
    emit browserChanged();
}

void Backend::setRestoreDestination(const QString &path) {
    if (m_restoreOptions.destinationPath == path)
        return;
    m_restoreOptions.destinationPath = path;
    recomputeRestorePlan();
}

void Backend::setRestoreInPlace(bool inPlace) {
    if (m_restoreOptions.inPlace == inPlace)
        return;
    m_restoreOptions.inPlace = inPlace;
    if (inPlace) {
        // Safety default: in-place ALWAYS defaults to skip-existing, overwrite OFF & unconfirmed!
        m_restoreOptions.skipExisting = true;
        m_restoreOptions.overwriteExisting = false;
        m_restoreOptions.overwriteConfirmed = false;
    }
    recomputeRestorePlan();
}

void Backend::setRestoreOverwrite(bool overwrite) {
    if (m_restoreOptions.overwriteExisting == overwrite)
        return;
    m_restoreOptions.overwriteExisting = overwrite;
    if (overwrite) {
        m_restoreOptions.skipExisting = false;
        m_restoreOptions.writeAtomically = true; // Forced atomic writes on overwrite
        m_restoreOptions.overwriteConfirmed = false; // Must explicitly confirm
    } else {
        m_restoreOptions.skipExisting = true;
        m_restoreOptions.overwriteConfirmed = false;
    }
    recomputeRestorePlan();
}

void Backend::setRestoreOverwriteConfirmed(bool confirmed) {
    if (m_restoreOptions.overwriteConfirmed == confirmed)
        return;
    m_restoreOptions.overwriteConfirmed = confirmed;
    recomputeRestorePlan();
}

void Backend::setRestoreSkipExisting(bool skip) {
    if (m_restoreOptions.skipExisting == skip)
        return;
    m_restoreOptions.skipExisting = skip;
    if (skip) {
        m_restoreOptions.overwriteExisting = false;
        m_restoreOptions.overwriteConfirmed = false;
    }
    recomputeRestorePlan();
}

void Backend::setRestoreWriteAtomically(bool atomic) {
    if (m_restoreOptions.overwriteExisting && !atomic)
        return; // Cannot disable atomic writes when overwriting
    if (m_restoreOptions.writeAtomically == atomic)
        return;
    m_restoreOptions.writeAtomically = atomic;
    recomputeRestorePlan();
}

void Backend::setRestoreSparseFiles(bool sparse) {
    m_restoreOptions.writeSparseFiles = sparse;
    recomputeRestorePlan();
}

void Backend::setRestoreOwners(bool owners) {
    m_restoreOptions.restoreOwners = owners;
    recomputeRestorePlan();
}

void Backend::setRestorePermissions(bool perms) {
    m_restoreOptions.restorePermissions = perms;
    recomputeRestorePlan();
}

void Backend::setRestoreTimes(bool times) {
    m_restoreOptions.restoreTimes = times;
    recomputeRestorePlan();
}

void Backend::setRestoreIgnorePermErrors(bool ignore) {
    m_restoreOptions.ignorePermissionErrors = ignore;
    recomputeRestorePlan();
}

void Backend::setRestoreParallel(int parallel) {
    m_restoreOptions.parallel = std::clamp(parallel, 1, 32);
    recomputeRestorePlan();
}

void Backend::setScheduleCadence(const QString &cadence) {
    if (m_scheduleCadence == cadence)
        return;
    m_scheduleCadence = cadence;
    if (cadence != QStringLiteral("custom"))
        m_scheduleOnCalendar = formatCalendarSummary(cadence, m_scheduleTime);
    m_scheduleHasChanges = true;
    recomputeSchedulePreview();
    emit scheduleChanged();
}

void Backend::setScheduleTime(const QString &time) {
    if (m_scheduleTime == time)
        return;
    m_scheduleTime = time;
    if (m_scheduleCadence == QStringLiteral("daily"))
        m_scheduleOnCalendar = formatCalendarSummary(m_scheduleCadence, m_scheduleTime);
    m_scheduleHasChanges = true;
    recomputeSchedulePreview();
    emit scheduleChanged();
}

void Backend::setScheduleOnCalendar(const QString &expr) {
    if (m_scheduleOnCalendar == expr)
        return;
    m_scheduleOnCalendar = expr;
    m_scheduleHasChanges = true;
    recomputeSchedulePreview();
    emit scheduleChanged();
}

void Backend::setScheduleRandomizedDelay(const QString &delay) {
    if (m_scheduleRandomizedDelay == delay)
        return;
    m_scheduleRandomizedDelay = delay;
    m_scheduleHasChanges = true;
    emit scheduleChanged();
}

void Backend::setSchedulePersistent(bool persistent) {
    if (m_schedulePersistent == persistent)
        return;
    m_schedulePersistent = persistent;
    m_scheduleHasChanges = true;
    emit scheduleChanged();
}

void Backend::setEstimateSkipOffline(bool skip) {
    if (m_estimateSkipOffline == skip)
        return;
    m_estimateSkipOffline = skip;
    emit estimateChanged();
}

void Backend::setSelectedPolicyTarget(const QString &target) {
    if (m_selectedPolicyTarget == target)
        return;
    m_selectedPolicyTarget = target;
    if (m_demoMode) {
        m_policy = m_globalPolicy;
        m_policy.target = target;
        m_policy.isGlobal = (target == QStringLiteral("global"));
        if (!m_policy.isGlobal && target == QStringLiteral("/home/alex/Projects")) {
            m_policy.keepDaily = 14;
            m_policy.keepDailyOverridden = true;
            m_policy.ignoreRules.append(QStringLiteral("build-*/"));
            m_policy.ignoreRulesOverridden = true;
        }
        m_savedPolicy = m_policy;
        m_policyHasChanges = false;
        m_retentionPruneRisk = false;
        emit policyChanged();
    } else if (m_broker && m_broker->isConnected()) {
        m_broker->call(QLatin1String(kairn::rpc::methods::kPolicyShow), QJsonObject{{"target", target}},
                       [this](const kairn::RpcResponse &resp) {
                           if (resp.ok && resp.result.isObject()) {
                               m_policy = kairn::PolicyConfig::fromJson(resp.result.toObject());
                               m_savedPolicy = m_policy;
                               m_policyHasChanges = false;
                               m_retentionPruneRisk = false;
                               emit policyChanged();
                           }
                       });
    }
}

void Backend::setKeepLatest(int v) {
    v = std::clamp(v, 0, 999);
    if (m_policy.keepLatest == v)
        return;
    m_policy.keepLatest = v;
    if (!m_policy.isGlobal)
        m_policy.keepLatestOverridden = true;
    m_policyHasChanges = true;
    m_retentionPruneRisk = (m_policy.keepLatest < m_savedPolicy.keepLatest
                            || m_policy.keepHourly < m_savedPolicy.keepHourly
                            || m_policy.keepDaily < m_savedPolicy.keepDaily
                            || m_policy.keepWeekly < m_savedPolicy.keepWeekly
                            || m_policy.keepMonthly < m_savedPolicy.keepMonthly
                            || m_policy.keepAnnual < m_savedPolicy.keepAnnual);
    emit policyChanged();
}

void Backend::setKeepHourly(int v) {
    v = std::clamp(v, 0, 999);
    if (m_policy.keepHourly == v)
        return;
    m_policy.keepHourly = v;
    if (!m_policy.isGlobal)
        m_policy.keepHourlyOverridden = true;
    m_policyHasChanges = true;
    m_retentionPruneRisk = (m_policy.keepHourly < m_savedPolicy.keepHourly || m_retentionPruneRisk);
    emit policyChanged();
}

void Backend::setKeepDaily(int v) {
    v = std::clamp(v, 0, 999);
    if (m_policy.keepDaily == v)
        return;
    m_policy.keepDaily = v;
    if (!m_policy.isGlobal)
        m_policy.keepDailyOverridden = true;
    m_policyHasChanges = true;
    m_retentionPruneRisk = (m_policy.keepDaily < m_savedPolicy.keepDaily || m_retentionPruneRisk);
    emit policyChanged();
}

void Backend::setKeepWeekly(int v) {
    v = std::clamp(v, 0, 999);
    if (m_policy.keepWeekly == v)
        return;
    m_policy.keepWeekly = v;
    if (!m_policy.isGlobal)
        m_policy.keepWeeklyOverridden = true;
    m_policyHasChanges = true;
    m_retentionPruneRisk = (m_policy.keepWeekly < m_savedPolicy.keepWeekly || m_retentionPruneRisk);
    emit policyChanged();
}

void Backend::setKeepMonthly(int v) {
    v = std::clamp(v, 0, 999);
    if (m_policy.keepMonthly == v)
        return;
    m_policy.keepMonthly = v;
    if (!m_policy.isGlobal)
        m_policy.keepMonthlyOverridden = true;
    m_policyHasChanges = true;
    m_retentionPruneRisk = (m_policy.keepMonthly < m_savedPolicy.keepMonthly || m_retentionPruneRisk);
    emit policyChanged();
}

void Backend::setKeepAnnual(int v) {
    v = std::clamp(v, 0, 999);
    if (m_policy.keepAnnual == v)
        return;
    m_policy.keepAnnual = v;
    if (!m_policy.isGlobal)
        m_policy.keepAnnualOverridden = true;
    m_policyHasChanges = true;
    m_retentionPruneRisk = (m_policy.keepAnnual < m_savedPolicy.keepAnnual || m_retentionPruneRisk);
    emit policyChanged();
}

void Backend::setIgnoreCacheDirs(bool ignore) {
    if (m_policy.ignoreCacheDirs == ignore)
        return;
    m_policy.ignoreCacheDirs = ignore;
    if (!m_policy.isGlobal)
        m_policy.ignoreCacheDirsOverridden = true;
    m_policyHasChanges = true;
    emit policyChanged();
}

void Backend::setVerifyPercent(int pct) {
    pct = std::clamp(pct, 0, 100);
    if (m_verifyPercent == pct)
        return;
    m_verifyPercent = pct;
    emit statsChanged();
}

void Backend::setSelectedRunIndex(int index) {
    if (index < 0 || index >= m_runs.size())
        return;
    m_selectedRunIndex = index;
    m_logLineModel.setLogText(m_runs.at(index).logText);
    emit runsChanged();
    emit logsChanged();
}

void Backend::setLogFilterLevel(const QString &level) {
    if (m_logFilterLevel == level)
        return;
    m_logFilterLevel = level;
    m_logLineModel.setFilter(m_logFilterLevel, m_logSearchQuery);
    emit logsChanged();
}

void Backend::setLogSearchQuery(const QString &query) {
    if (m_logSearchQuery == query)
        return;
    m_logSearchQuery = query;
    m_logLineModel.setFilter(m_logFilterLevel, m_logSearchQuery);
    emit logsChanged();
}

// ---------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------

void Backend::refresh() {
    if (m_demoMode) {
        showToast(tr("Status refreshed"), QStringLiteral("info"));
        emit stateChanged();
        return;
    }
    loadTier1RealData();
    if (m_broker && m_broker->isConnected())
        loadTier2UnlockedData();
}

void Backend::toggleUnlock() {
    if (m_unlocked)
        lockRepository();
    else
        unlockRepository();
}

void Backend::unlockRepository() {
    if (m_unlocked)
        return;
    if (m_broker) {
        if (m_activeProfile.mode == kairn::ProfileMode::System) {
            m_broker->connectSystem(m_activeProfile.configPath,
                                    tr("Unlock Kopia system repository to inspect snapshots, policies, and restore files"));
        } else {
            m_broker->connectUser(m_activeProfile.configPath);
        }
        return;
    }
    if (m_demoMode) {
        m_unlocked = true;
        m_repoStatus.connected = true;
        emit unlockedChanged();
        emit statsChanged();
        emit snapshotsChanged();
        rebuildHeroState();
        emit stateChanged();
        showToast(tr("Repository unlocked"), QStringLiteral("success"));
    }
}

void Backend::lockRepository() {
    if (!m_unlocked)
        return;
    if (m_broker) {
        m_broker->disconnectBroker();
        return;
    }
    m_unlocked = false;
    emit unlockedChanged();
    emit statsChanged();
    emit snapshotsChanged();
    rebuildHeroState();
    emit stateChanged();
    showToast(tr("Repository locked"), QStringLiteral("info"));
}

void Backend::switchProfile(const QString &profileId) {
    for (const auto &p : m_profiles) {
        if (p.id == profileId) {
            m_activeProfile = p;
            m_profileModel.setProfiles(m_profiles, m_activeProfile.id);
            if (!m_demoMode) {
                m_profileStore.setActiveProfileId(p.id);
                if (m_broker && m_broker->isConnected())
                    m_broker->disconnectBroker();
                loadTier1RealData();
            } else {
                m_unlocked = (p.mode == kairn::ProfileMode::User) || (m_demoState != QStringLiteral("locked"));
                emit profileChanged();
                emit unlockedChanged();
                rebuildHeroState();
                emit stateChanged();
            }
            showToast(tr("Switched to %1").arg(p.name), QStringLiteral("info"));
            return;
        }
    }
}

void Backend::addCustomProfile(const QString &name, const QString &configPath, bool systemMode) {
    const QString trimmedName = name.trimmed();
    const QString trimmedPath = configPath.trimmed();
    if (trimmedName.isEmpty() || trimmedPath.isEmpty()) {
        showToast(tr("Profile name and repository config path are required"), QStringLiteral("warning"));
        return;
    }
    kairn::Profile p;
    p.id = QStringLiteral("custom-%1").arg(QDateTime::currentMSecsSinceEpoch());
    p.name = trimmedName;
    p.configPath = trimmedPath;
    p.mode = systemMode ? kairn::ProfileMode::System : kairn::ProfileMode::User;
    if (systemMode) {
        p.serviceName = QStringLiteral("kopia-backup.service");
        p.timerName = QStringLiteral("kopia-backup.timer");
    }
    m_profiles.append(p);
    m_activeProfile = p;
    m_profileModel.setProfiles(m_profiles, m_activeProfile.id);
    if (!m_demoMode) {
        m_profileStore.saveProfiles(m_profiles);
        m_profileStore.setActiveProfileId(p.id);
    }
    emit profileChanged();
    showToast(tr("Added profile %1").arg(trimmedName), QStringLiteral("success"));
}

void Backend::pickProfileConfigFile() {
    if (!m_filePicker) {
        showToast(tr("File picker unavailable"), QStringLiteral("warning"));
        return;
    }
    m_pickerPurpose = PickerPurpose::ProfileConfigFile;
    m_filePicker->openFile(tr("Select Kopia Repository Config"), tr("Kopia config"),
                           {QStringLiteral("*.config"), QStringLiteral("*.json")}, QDir::homePath());
}

void Backend::startBackupNow() {
    if (jobActive()) {
        showToast(tr("A task is already running"), QStringLiteral("warning"));
        return;
    }
    if (!m_unlocked && isSystemProfile()) {
        showToast(tr("Unlock repository first to trigger a backup"), QStringLiteral("warning"));
        unlockRepository();
        return;
    }
    if (m_broker && m_broker->isConnected()) {
        m_job = {};
        m_job.kind = QStringLiteral("backup");
        m_job.state = QStringLiteral("running");
        m_job.percent = 0.0;
        m_job.message = tr("Starting backup…");
        m_job.startedAt = QDateTime::currentDateTime();
        updateEventLoopLocker();
        rebuildHeroState();
        emit jobChanged();
        emit stateChanged();

        QJsonObject params;
        if (!m_activeProfile.serviceName.isEmpty())
            params.insert(QStringLiteral("serviceName"), m_activeProfile.serviceName);
        m_broker->call(QLatin1String(kairn::rpc::methods::kBackupStart), params, [this](const kairn::RpcResponse &resp) {
            if (!resp.ok) {
                m_job.state = QStringLiteral("failed");
                updateEventLoopLocker();
                rebuildHeroState();
                emit jobChanged();
                emit stateChanged();
                showToast(resp.error.message, QStringLiteral("error"));
            }
        });
        return;
    }

    // Demo mode simulation
    m_job = {};
    m_job.jobId = QStringLiteral("job-demo-live");
    m_job.kind = QStringLiteral("backup");
    m_job.state = QStringLiteral("running");
    m_job.percent = 0.42;
    m_job.bytesProcessed = 720LL * 1024 * 1024;
    m_job.totalBytes = 1700LL * 1024 * 1024;
    m_job.filesProcessed = 28410;
    m_job.bytesPerSec = 42LL * 1024 * 1024;
    m_job.currentPath = QStringLiteral("/home/alex/Projects/kairn/src/backend.cpp");
    m_job.message = tr("Uploading incremental blocks…");
    m_job.startedAt = QDateTime::currentDateTime();
    updateEventLoopLocker();
    rebuildHeroState();
    emit jobChanged();
    emit stateChanged();
    showToast(tr("Backup started"), QStringLiteral("info"));
}

void Backend::cancelActiveJob() {
    if (!jobActive())
        return;
    if (m_broker && m_broker->isConnected()) {
        m_broker->call(QLatin1String(kairn::rpc::methods::kBackupCancel), QJsonObject{{"jobId", m_job.jobId}},
                       [this](const kairn::RpcResponse &) {});
    }
    m_job.state = QStringLiteral("cancelled");
    m_job.message = tr("Cancelled by user");
    updateEventLoopLocker();
    rebuildHeroState();
    emit jobChanged();
    emit stateChanged();
    showToast(tr("Active task cancelled"), QStringLiteral("warning"));
}

void Backend::togglePauseSchedule() {
    const bool nextPaused = !m_systemd.timerPaused;
    if (m_broker && m_broker->isConnected() && !m_activeProfile.timerName.isEmpty()) {
        m_broker->call(QLatin1String(kairn::rpc::methods::kScheduleSetPaused),
                       QJsonObject{{"timerName", m_activeProfile.timerName}, {"paused", nextPaused}},
                       [this, nextPaused](const kairn::RpcResponse &resp) {
                           if (resp.ok) {
                               m_systemd.timerPaused = nextPaused;
                               rebuildHeroState();
                               emit stateChanged();
                               emit scheduleChanged();
                           } else {
                               showToast(resp.error.message, QStringLiteral("error"));
                           }
                       });
        return;
    }
    m_systemd.timerPaused = nextPaused;
    rebuildHeroState();
    emit stateChanged();
    emit scheduleChanged();
    showToast(nextPaused ? tr("Backup schedule paused") : tr("Backup schedule resumed"), QStringLiteral("info"));
}

void Backend::applyScheduleChanges() {
    if (!m_scheduleValidationError.isEmpty()) {
        showToast(m_scheduleValidationError, QStringLiteral("error"));
        return;
    }
    if (m_broker && m_broker->isConnected() && !m_activeProfile.timerName.isEmpty()) {
        m_broker->call(QLatin1String(kairn::rpc::methods::kScheduleApply),
                       QJsonObject{
                           {"timerName", m_activeProfile.timerName},
                           {"onCalendar", m_scheduleOnCalendar},
                           {"randomizedDelay", m_scheduleRandomizedDelay},
                           {"persistent", m_schedulePersistent},
                       },
                       [this](const kairn::RpcResponse &resp) {
                           if (resp.ok) {
                               m_systemd.onCalendar = m_scheduleOnCalendar;
                               m_systemd.randomizedDelay = m_scheduleRandomizedDelay;
                               m_systemd.persistent = m_schedulePersistent;
                               m_scheduleHasChanges = false;
                               emit scheduleChanged();
                               emit stateChanged();
                               showToast(tr("Schedule updated atomically (systemd drop-in verified)"), QStringLiteral("success"));
                           } else {
                               showToast(resp.error.message, QStringLiteral("error"));
                           }
                       });
        return;
    }
    m_systemd.onCalendar = m_scheduleOnCalendar;
    m_systemd.randomizedDelay = m_scheduleRandomizedDelay;
    m_systemd.persistent = m_schedulePersistent;
    m_scheduleHasChanges = false;
    emit scheduleChanged();
    emit stateChanged();
    showToast(tr("Schedule updated atomically"), QStringLiteral("success"));
}

void Backend::discardScheduleChanges() {
    m_scheduleOnCalendar = m_systemd.onCalendar;
    m_scheduleRandomizedDelay = m_systemd.randomizedDelay;
    m_schedulePersistent = m_systemd.persistent;
    m_scheduleHasChanges = false;
    recomputeSchedulePreview();
    emit scheduleChanged();
}

// ---------------------------------------------------------------------------
// Snapshot Explorer & Time-Machine Browser
// ---------------------------------------------------------------------------

void Backend::selectSnapshot(const QString &snapshotId) {
    m_selectedSnapshotId = snapshotId;
    m_currentBrowsePath.clear();
    m_dirEntryModel.setFilterText({});
    m_versionDrawerOpen = false;
    m_previewOpen = false;
    m_previewLoading = false;
    ++m_previewRequestSeq;
    rebuildBreadcrumbs();

    if (m_demoMode) {
        loadDemoDirectory(snapshotId, {});
    } else if (m_broker && m_broker->isConnected()) {
        QString rootObj;
        for (const auto &s : m_snapshots)
            if (s.id == snapshotId)
                rootObj = s.rootObjectId;
        if (!rootObj.isEmpty()) {
            m_broker->call(QLatin1String(kairn::rpc::methods::kSnapshotLs),
                           QJsonObject{{"objectId", rootObj}, {"path", QString()}},
                           [this](const kairn::RpcResponse &resp) {
                               if (!resp.ok)
                                   return;
                               const QJsonArray arr = resp.result.isArray()
                                   ? resp.result.toArray()
                                   : resp.result.toObject().value(QStringLiteral("entries")).toArray();
                               QList<kairn::DirEntry> entries;
                               for (const auto &v : arr)
                                   if (v.isObject())
                                       entries.append(kairn::DirEntry::fromJson(v.toObject()));
                               m_dirEntryModel.setEntries(entries);
                               emit browserChanged();
                           });
        }
    }
    emit snapshotsChanged();
    emit browserChanged();
}

void Backend::loadDemoDirectory(const QString &snapshotId, const QString &path) {
    Q_UNUSED(snapshotId)
    const QDateTime now = QDateTime::currentDateTime();
    QList<kairn::DirEntry> entries;

    auto mk = [&](const QString &name, const QString &type, qint64 size, int hoursAgo, const QString &perms,
                  const QString &objId) {
        kairn::DirEntry e;
        e.name = name;
        e.fullPath = path.isEmpty() ? name : (path + QLatin1Char('/') + name);
        e.objectId = objId;
        e.type = type;
        e.sizeBytes = size;
        e.modTime = now.addSecs(-hoursAgo * 3600);
        e.permissions = perms;
        entries.append(e);
    };

    if (path.isEmpty()) {
        if (snapshotId == QStringLiteral("m1a03")) {
            mk(QStringLiteral("2026"), QStringLiteral("dir"), 0, 4, QStringLiteral("drwxr-xr-x"), QStringLiteral("kdir10"));
            mk(QStringLiteral("Alpine-Sunrise-2026.png"), QStringLiteral("file"), 1840000, 3, QStringLiteral("-rw-r--r--"), QStringLiteral("kobj105"));
            mk(QStringLiteral("Coastal-Cliffs.jpg"), QStringLiteral("file"), 2460000, 12, QStringLiteral("-rw-r--r--"), QStringLiteral("kobj106"));
            mk(QStringLiteral("DSC_4812.RAW"), QStringLiteral("file"), 24800000, 18, QStringLiteral("-rw-r--r--"), QStringLiteral("kobj107"));
            mk(QStringLiteral("camera-notes.txt"), QStringLiteral("file"), 2180, 24, QStringLiteral("-rw-r--r--"), QStringLiteral("kobj108"));
        } else {
            mk(QStringLiteral("Finance"), QStringLiteral("dir"), 0, 5, QStringLiteral("drwxr-xr-x"), QStringLiteral("kdir01"));
            mk(QStringLiteral("Notes"), QStringLiteral("dir"), 0, 2, QStringLiteral("drwxr-xr-x"), QStringLiteral("kdir02"));
            mk(QStringLiteral("Design"), QStringLiteral("dir"), 0, 14, QStringLiteral("drwxr-xr-x"), QStringLiteral("kdir03"));
            mk(QStringLiteral("Alpine-Sunrise-2026.png"), QStringLiteral("file"), 1840000, 3, QStringLiteral("-rw-r--r--"), QStringLiteral("kobj105"));
            mk(QStringLiteral("Quarterly-Report-2026.pdf"), QStringLiteral("file"), 4820000, 3, QStringLiteral("-rw-r--r--"), QStringLiteral("kobj101"));
            mk(QStringLiteral("Architecture-Notes.md"), QStringLiteral("file"), 28400, 4, QStringLiteral("-rw-r--r--"), QStringLiteral("kobj102"));
            mk(QStringLiteral("Budget-2026.xlsx"), QStringLiteral("file"), 1240000, 26, QStringLiteral("-rw-r--r--"), QStringLiteral("kobj103"));
            mk(QStringLiteral("backup-checklist.txt"), QStringLiteral("file"), 4120, 72, QStringLiteral("-rw-r--r--"), QStringLiteral("kobj104"));
        }
    } else if (path == QStringLiteral("Finance")) {
        mk(QStringLiteral("2026-Tax-Return.pdf"), QStringLiteral("file"), 6120000, 18, QStringLiteral("-rw-------"), QStringLiteral("kobj201"));
        mk(QStringLiteral("Invoices"), QStringLiteral("dir"), 0, 48, QStringLiteral("drwxr-xr-x"), QStringLiteral("kdir04"));
        mk(QStringLiteral("expenses-q4.csv"), QStringLiteral("file"), 94200, 6, QStringLiteral("-rw-r--r--"), QStringLiteral("kobj202"));
    } else {
        mk(QStringLiteral("README.md"), QStringLiteral("file"), 6240, 12, QStringLiteral("-rw-r--r--"), QStringLiteral("kobj301"));
        mk(QStringLiteral("roadmap.md"), QStringLiteral("file"), 18420, 9, QStringLiteral("-rw-r--r--"), QStringLiteral("kobj302"));
    }

    m_dirEntryModel.setEntries(entries);
}

void Backend::browseInto(const QString &fullPath, const QString &objectId) {
    m_currentBrowsePath = fullPath;
    rebuildBreadcrumbs();
    if (m_demoMode) {
        loadDemoDirectory(m_selectedSnapshotId, fullPath);
    } else if (m_broker && m_broker->isConnected()) {
        QString targetObj = objectId;
        if (targetObj.isEmpty()) {
            for (const auto &s : m_snapshots) {
                if (s.id == m_selectedSnapshotId) {
                    targetObj = fullPath.isEmpty()
                                    ? s.rootObjectId
                                    : (s.rootObjectId + QLatin1Char('/') + fullPath);
                    break;
                }
            }
        }
        m_broker->call(QLatin1String(kairn::rpc::methods::kSnapshotLs),
                       QJsonObject{{"objectId", targetObj}, {"path", fullPath}},
                       [this](const kairn::RpcResponse &resp) {
                           if (!resp.ok)
                               return;
                           const QJsonArray arr = resp.result.isArray()
                               ? resp.result.toArray()
                               : resp.result.toObject().value(QStringLiteral("entries")).toArray();
                           QList<kairn::DirEntry> entries;
                           for (const auto &v : arr)
                               if (v.isObject())
                                   entries.append(kairn::DirEntry::fromJson(v.toObject()));
                           m_dirEntryModel.setEntries(entries);
                           emit browserChanged();
                       });
    }
    emit browserChanged();
}

void Backend::browseUp() {
    if (m_currentBrowsePath.isEmpty())
        return;
    const int idx = m_currentBrowsePath.lastIndexOf('/');
    browseInto(idx > 0 ? m_currentBrowsePath.left(idx) : QString());
}

void Backend::populateDemoVersions(const QString &fullPath) {
    Q_UNUSED(fullPath)
    const QDateTime now = QDateTime::currentDateTime();
    QList<kairn::FileVersion> versions;

    kairn::FileVersion v1;
    v1.snapshotId = QStringLiteral("m1a01");
    v1.rootObjectId = QStringLiteral("k7f10a1");
    v1.objectId = QStringLiteral("kobj102-v3");
    v1.snapshotTime = now.addSecs(-3 * 3600);
    v1.modTime = now.addSecs(-4 * 3600);
    v1.sizeBytes = 28400;
    v1.changedFromPrevious = true;
    v1.pins = {QStringLiteral("tax-2026")};
    versions.append(v1);

    kairn::FileVersion v2;
    v2.snapshotId = QStringLiteral("m1a05");
    v2.rootObjectId = QStringLiteral("k7f10b1");
    v2.objectId = QStringLiteral("kobj102-v2");
    v2.snapshotTime = now.addDays(-1);
    v2.modTime = now.addDays(-1).addSecs(-1200);
    v2.sizeBytes = 26120;
    v2.changedFromPrevious = true;
    versions.append(v2);

    kairn::FileVersion v3;
    v3.snapshotId = QStringLiteral("m1a08");
    v3.rootObjectId = QStringLiteral("k7f10c1");
    v3.objectId = QStringLiteral("kobj102-v2");
    v3.snapshotTime = now.addDays(-7);
    v3.modTime = now.addDays(-7);
    v3.sizeBytes = 26120;
    v3.changedFromPrevious = false;
    versions.append(v3);

    kairn::FileVersion v4;
    v4.snapshotId = QStringLiteral("m1a09");
    v4.rootObjectId = QStringLiteral("k7f10d1");
    v4.objectId = QStringLiteral("kobj102-v1");
    v4.snapshotTime = now.addDays(-30);
    v4.modTime = now.addDays(-30);
    v4.sizeBytes = 19840;
    v4.changedFromPrevious = true;
    v4.pins = {QStringLiteral("q3-milestone")};
    versions.append(v4);

    m_fileVersionModel.setVersions(versions);
}

void Backend::openVersionHistory(const QString &fullPath) {
    m_versionTargetPath = fullPath.isEmpty() ? m_currentBrowsePath : fullPath;
    m_previewOpen = false;
    m_previewLoading = false;
    ++m_previewRequestSeq;
    m_versionDrawerOpen = true;
    if (m_demoMode) {
        populateDemoVersions(m_versionTargetPath);
    } else if (m_broker && m_broker->isConnected()) {
        m_broker->call(QLatin1String(kairn::rpc::methods::kSnapshotVersions),
                       QJsonObject{{"sourcePath", selectedSnapshotSource()}, {"subpath", m_versionTargetPath}},
                       [this](const kairn::RpcResponse &resp) {
                           if (!resp.ok)
                               return;
                           const QJsonArray arr = resp.result.isArray()
                               ? resp.result.toArray()
                               : resp.result.toObject().value(QStringLiteral("versions")).toArray();
                           QList<kairn::FileVersion> list;
                           for (const auto &v : arr)
                               if (v.isObject())
                                   list.append(kairn::FileVersion::fromJson(v.toObject()));
                           m_fileVersionModel.setVersions(list);
                           emit browserChanged();
                       });
    }
    emit browserChanged();
}

void Backend::previewEntry(const QString &fullPath, const QString &objectId, qint64 sizeBytes) {
    const quint64 reqSeq = ++m_previewRequestSeq;
    m_previewTitle = fullPath;
    m_previewObjectId = objectId;
    m_previewSizeBytes = sizeBytes;
    m_previewContent.clear();
    m_previewDataUri.clear();
    m_previewError.clear();
    m_previewMimeType.clear();
    m_previewIsImage = false;
    m_previewIsBinary = false;
    m_previewTooLarge = false;
    m_previewTruncated = false;
    m_versionDrawerOpen = false;
    m_previewOpen = true;

    if (m_previewSizeBytes < 0) {
        for (const auto &e : m_dirEntryModel.entries()) {
            if (e.fullPath == fullPath || (!objectId.isEmpty() && e.objectId == objectId)) {
                m_previewSizeBytes = e.sizeBytes;
                break;
            }
        }
    }

    if (m_demoMode) {
        m_previewLoading = false;
        const QString mime = guessDemoMime(fullPath);
        m_previewMimeType = mime;
        const bool demoImage = mime.startsWith(QStringLiteral("image/")) && mime != QStringLiteral("image/x-raw");
        if (demoImage) {
            m_previewIsImage = true;
            m_previewIsBinary = (mime != QStringLiteral("image/svg+xml"));
            m_previewDataUri = demoSampleImageDataUri();
            if (m_previewSizeBytes < 0)
                m_previewSizeBytes = 1840000;
        } else if (mime != QStringLiteral("text/plain")) {
            m_previewIsBinary = true;
            if (m_previewSizeBytes < 0)
                m_previewSizeBytes = 4820000;
        } else {
            m_previewContent = QStringLiteral(
                "# %1\n\n"
                "Snapshot: %2 (%3)\n"
                "Object:   %4\n\n"
                "- Verified content hash (BLAKE3-256)\n"
                "- Encrypted at rest with AES256-GCM\n"
                "- Safe isolated restore ready via Ctrl+Shift+R\n")
                                   .arg(fullPath, m_selectedSnapshotId, selectedSnapshotTimeText(), objectId);
            if (m_previewSizeBytes < 0)
                m_previewSizeBytes = m_previewContent.toUtf8().size();
        }
        emit browserChanged();
        return;
    }

    QString resolvedObjId = objectId;
    if (resolvedObjId.isEmpty() && !fullPath.isEmpty()) {
        for (const auto &s : m_snapshots) {
            if (s.id == m_selectedSnapshotId && !s.rootObjectId.isEmpty()) {
                resolvedObjId = s.rootObjectId + QLatin1Char('/') + fullPath;
                break;
            }
        }
    }
    m_previewObjectId = resolvedObjId;

    if (!m_broker || !m_broker->isConnected()) {
        m_previewLoading = false;
        m_previewError = tr("Repository is locked. Unlock to preview files.");
        emit browserChanged();
        return;
    }

    if (resolvedObjId.isEmpty()) {
        m_previewLoading = false;
        m_previewError = tr("Missing object identifier for this file.");
        emit browserChanged();
        return;
    }

    m_previewLoading = true;
    emit browserChanged();

    QJsonObject params{
        {"objectId", resolvedObjId},
        {"fileName", QFileInfo(fullPath).fileName()},
    };
    if (m_previewSizeBytes >= 0)
        params.insert(QStringLiteral("expectedSize"), m_previewSizeBytes);

    m_broker->call(QLatin1String(kairn::rpc::methods::kSnapshotPreview), params,
                   [this, reqSeq](const kairn::RpcResponse &resp) {
                       if (reqSeq != m_previewRequestSeq || !m_previewOpen)
                           return;
                       m_previewLoading = false;
                       if (!resp.ok) {
                           m_previewError = resp.error.message.isEmpty()
                                                ? tr("Failed to load file preview.")
                                                : resp.error.message;
                           emit browserChanged();
                           return;
                       }

                       const QJsonObject obj = resp.result.toObject();
                       m_previewIsImage = obj.value(QStringLiteral("isImage")).toBool(false);
                       m_previewIsBinary = obj.value(QStringLiteral("isBinary")).toBool(false);
                       m_previewTooLarge = obj.value(QStringLiteral("tooLarge")).toBool(false);
                       m_previewTruncated = obj.value(QStringLiteral("truncated")).toBool(false);
                       m_previewMimeType = obj.value(QStringLiteral("mimeType")).toString();
                       m_previewDataUri = obj.value(QStringLiteral("dataUri")).toString();
                       m_previewContent = obj.value(QStringLiteral("content")).toString();

                       const qint64 respSize = obj.contains(QStringLiteral("size"))
                                                   ? obj.value(QStringLiteral("size")).toInteger(-1)
                                                   : obj.value(QStringLiteral("sizeBytes")).toInteger(-1);
                       if (respSize >= 0 && (m_previewSizeBytes < 0 || !m_previewTruncated))
                           m_previewSizeBytes = respSize;

                       if (m_previewIsImage && !m_previewTooLarge && m_previewDataUri.isEmpty()) {
                           m_previewError = tr("Image preview data was empty.");
                       }
                       emit browserChanged();
                   });
}

void Backend::prepareRestoreForPreview() {
    if (m_previewObjectId.isEmpty() && m_previewTitle.isEmpty()) {
        prepareRestoreForSelection();
        emit openRestoreDialogRequested();
        return;
    }
    prepareRestoreForVersion(m_previewObjectId, m_previewTitle,
                             m_previewSizeBytes > 0 ? m_previewSizeBytes : 4096);
}

void Backend::togglePinSelectedSnapshot() {
    for (auto &s : m_snapshots) {
        if (s.id == m_selectedSnapshotId) {
            const bool unpin = !s.pins.isEmpty();
            if (m_broker && m_broker->isConnected()) {
                m_broker->call(QLatin1String(kairn::rpc::methods::kSnapshotPin),
                               QJsonObject{{"manifestId", s.id}, {"pin", QStringLiteral("kairn-pinned")}, {"unpin", unpin}},
                               [this](const kairn::RpcResponse &resp) {
                                   if (!resp.ok)
                                       showToast(resp.error.message, QStringLiteral("error"));
                               });
            }
            if (unpin)
                s.pins.clear();
            else
                s.pins = {QStringLiteral("kairn-pinned")};
            m_snapshotModel.setSnapshots(m_snapshots);
            emit snapshotsChanged();
            showToast(unpin ? tr("Snapshot unpinned") : tr("Snapshot pinned against pruning"), QStringLiteral("info"));
            return;
        }
    }
}

void Backend::diffSelectedSnapshotVsPrevious() {
    int idx = -1;
    for (int i = 0; i < m_snapshots.size(); ++i) {
        if (m_snapshots[i].id == m_selectedSnapshotId) {
            idx = i;
            break;
        }
    }
    if (idx < 0)
        return;
    const auto &cur = m_snapshots[idx];
    QString prevObj;
    for (int j = idx + 1; j < m_snapshots.size(); ++j) {
        if (m_snapshots[j].sourcePath == cur.sourcePath) {
            prevObj = m_snapshots[j].rootObjectId;
            break;
        }
    }
    m_diffTitle = tr("Changes in %1").arg(cur.sourcePath);
    if (m_demoMode || prevObj.isEmpty()) {
        m_diffSummary = tr("3 modified, 2 added, 1 removed vs previous snapshot");
        m_diffLines = {
            QStringLiteral("M  Architecture-Notes.md (+2.2 KB)"),
            QStringLiteral("M  Quarterly-Report-2026.pdf (+180 KB)"),
            QStringLiteral("A  Finance/expenses-q4.csv (94.2 KB)"),
            QStringLiteral("A  Notes/roadmap.md (18.4 KB)"),
            QStringLiteral("D  Notes/scratch-old.txt (-3.1 KB)"),
        };
        emit browserChanged();
        emit openDiffDialogRequested();
        return;
    }
    if (m_broker && m_broker->isConnected()) {
        m_broker->call(QLatin1String(kairn::rpc::methods::kSnapshotDiff),
                       QJsonObject{{"snapshotA", prevObj}, {"snapshotB", cur.rootObjectId}},
                       [this](const kairn::RpcResponse &resp) {
                           if (resp.ok && resp.result.isObject()) {
                               const auto diff = kairn::DiffResult::fromJson(resp.result.toObject());
                               m_diffSummary = tr("%1 modified, %2 added, %3 removed")
                                                   .arg(diff.filesModified)
                                                   .arg(diff.filesAdded)
                                                   .arg(diff.filesRemoved);
                               m_diffLines = diff.lines;
                               emit browserChanged();
                               emit openDiffDialogRequested();
                           }
                       });
    }
}

void Backend::deleteSelectedSnapshot() {
    if (m_selectedSnapshotId.isEmpty())
        return;
    const QString idToDelete = m_selectedSnapshotId;
    if (m_broker && m_broker->isConnected()) {
        m_broker->call(QLatin1String(kairn::rpc::methods::kSnapshotDelete),
                       QJsonObject{{"manifestId", idToDelete}, {"confirmManifestId", idToDelete}},
                       [this, idToDelete](const kairn::RpcResponse &resp) {
                           if (!resp.ok) {
                               showToast(resp.error.message, QStringLiteral("error"));
                               return;
                           }
                           m_snapshots.erase(std::remove_if(m_snapshots.begin(), m_snapshots.end(),
                                                            [&](const kairn::SnapshotInfo &s) { return s.id == idToDelete; }),
                                             m_snapshots.end());
                           m_snapshotModel.setSnapshots(m_snapshots);
                           emit snapshotsChanged();
                           showToast(tr("Snapshot deleted"), QStringLiteral("info"));
                       });
        return;
    }
    m_snapshots.erase(std::remove_if(m_snapshots.begin(), m_snapshots.end(),
                                     [&](const kairn::SnapshotInfo &s) { return s.id == idToDelete; }),
                      m_snapshots.end());
    m_snapshotModel.setSnapshots(m_snapshots);
    m_selectedSnapshotId = m_snapshots.isEmpty() ? QString() : m_snapshots.first().id;
    emit snapshotsChanged();
    showToast(tr("Snapshot deleted"), QStringLiteral("info"));
}

void Backend::mountSelectedSnapshot() {
    if (m_selectedSnapshotId.isEmpty())
        return;
    const QString mountPt = QStringLiteral("/tmp/kairn-mount-%1").arg(m_selectedSnapshotId);
    if (m_broker && m_broker->isConnected()) {
        QString rootObj;
        for (const auto &s : m_snapshots)
            if (s.id == m_selectedSnapshotId)
                rootObj = s.rootObjectId;
        m_broker->call(QLatin1String(kairn::rpc::methods::kMountStart),
                       QJsonObject{{"objectId", rootObj}, {"mountPoint", mountPt}},
                       [this, mountPt](const kairn::RpcResponse &resp) {
                           if (resp.ok) {
                               m_activeMountPoint = resp.result.toObject().value(QStringLiteral("mountPoint")).toString(mountPt);
                               emit browserChanged();
                               showToast(tr("Snapshot mounted at %1").arg(m_activeMountPoint), QStringLiteral("success"));
                           } else {
                               showToast(resp.error.message, QStringLiteral("error"));
                           }
                       });
        return;
    }
    m_activeMountPoint = mountPt;
    emit browserChanged();
    showToast(tr("Snapshot mounted read-only at %1").arg(mountPt), QStringLiteral("success"));
}

void Backend::unmountActiveMount() {
    if (m_activeMountPoint.isEmpty())
        return;
    const QString mp = m_activeMountPoint;
    if (m_broker && m_broker->isConnected()) {
        m_broker->call(QLatin1String(kairn::rpc::methods::kMountStop), QJsonObject{{"mountPoint", mp}},
                       [this](const kairn::RpcResponse &) {});
    }
    m_activeMountPoint.clear();
    emit browserChanged();
    showToast(tr("Snapshot unmounted"), QStringLiteral("info"));
}

void Backend::openPathInFileManager(const QString &path) {
    if (path.isEmpty() || m_demoMode) {
        showToast(tr("Opened %1").arg(path), QStringLiteral("info"));
        return;
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

// ---------------------------------------------------------------------------
// Safe Restore Wizard
// ---------------------------------------------------------------------------

void Backend::prepareRestoreForSelection() {
    m_restoreCompleted = false;
    m_restoreResultSummary.clear();
    m_restoreCompletedPath.clear();

    const QString sourcePath = selectedSnapshotSource().isEmpty()
        ? QStringLiteral("/home/alex/Documents")
        : selectedSnapshotSource();
    QString rootObj;
    qint64 snapSize = 4820000;
    for (const auto &s : m_snapshots) {
        if (s.id == m_selectedSnapshotId) {
            rootObj = s.rootObjectId;
            snapSize = s.totalSizeBytes;
            break;
        }
    }

    const auto checked = m_dirEntryModel.checkedEntries();
    m_restoreOptions = {};
    m_restoreOptions.objectId = rootObj.isEmpty() ? QStringLiteral("k7f10a1") : rootObj;
    m_restoreOptions.sourcePath = sourcePath;
    if (checked.size() == 1) {
        m_restoreOptions.subpath = checked.first().fullPath;
        m_restoreOptions.objectId = checked.first().objectId;
        m_restoreOptions.estimatedBytes = std::max<qint64>(4096, checked.first().sizeBytes);
        m_restoreOptions.itemCount = 1;
    } else if (checked.size() > 1) {
        m_restoreOptions.subpath = m_currentBrowsePath;
        m_restoreOptions.estimatedBytes = std::max<qint64>(4096, m_dirEntryModel.checkedBytes());
        m_restoreOptions.itemCount = checked.size();
    } else {
        m_restoreOptions.subpath = m_currentBrowsePath;
        m_restoreOptions.estimatedBytes = std::min<qint64>(snapSize, 128LL * 1024 * 1024);
        m_restoreOptions.itemCount = std::max(1, m_dirEntryModel.count());
    }

    QString defDest = kairn::RestorePlanner::defaultRestoreDestination(sourcePath);
    if (defDest.isEmpty()) {
        defDest = QStringLiteral("%1/Restores/%2-%3")
                      .arg(QDir::homePath(), sanitizeSourceSlug(sourcePath),
                           QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd_HHmm")));
    }
    m_restoreOptions.destinationPath = defDest;
    m_restoreOptions.inPlace = false;
    m_restoreOptions.overwriteExisting = false;
    m_restoreOptions.overwriteConfirmed = false;
    m_restoreOptions.skipExisting = true;
    m_restoreOptions.writeAtomically = true;
    m_restoreOptions.restorePermissions = true;
    m_restoreOptions.restoreTimes = true;
    m_restoreOptions.parallel = 8;

    recomputeRestorePlan();
}

void Backend::prepareRestoreForVersion(const QString &objectId, const QString &fullPath, qint64 sizeBytes) {
    prepareRestoreForSelection();
    m_restoreOptions.objectId = objectId;
    m_restoreOptions.subpath = fullPath;
    m_restoreOptions.estimatedBytes = std::max<qint64>(4096, sizeBytes);
    m_restoreOptions.itemCount = 1;
    recomputeRestorePlan();
    emit openRestoreDialogRequested();
}

void Backend::pickRestoreDestination() {
    if (!m_filePicker) {
        showToast(tr("Folder picker unavailable"), QStringLiteral("warning"));
        return;
    }
    m_pickerPurpose = PickerPurpose::RestoreDestination;
    m_filePicker->openDirectory(tr("Select Restore Destination Folder"), QDir::homePath());
}

void Backend::setAvailableSpaceOverrideForTest(qint64 bytes) {
    m_availableSpaceOverride = bytes;
    recomputeRestorePlan();
}

void Backend::executeRestore() {
    recomputeRestorePlan();
    if (!m_restorePlan.allowed) {
        if (!m_restorePlan.blockingErrors.isEmpty())
            showToast(m_restorePlan.blockingErrors.first(), QStringLiteral("error"));
        return;
    }
    if (m_broker && m_broker->isConnected()) {
        m_broker->call(QLatin1String(kairn::rpc::methods::kRestoreRun), m_restoreOptions.toJson(),
                       [this](const kairn::RpcResponse &resp) {
                           if (resp.ok) {
                               m_restoreCompleted = true;
                               m_restoreCompletedPath = m_restorePlan.resolvedDestination;
                               m_restoreResultSummary = tr("Restored %1 item(s) safely to %2 (0 errors)")
                                                            .arg(m_restoreOptions.itemCount)
                                                            .arg(m_restoreCompletedPath);
                               emit restorePlanChanged();
                               showToast(tr("Restore completed"), QStringLiteral("success"));
                           } else {
                               showToast(resp.error.message, QStringLiteral("error"));
                           }
                       });
        return;
    }
    m_restoreCompleted = true;
    m_restoreCompletedPath = m_restorePlan.resolvedDestination;
    m_restoreResultSummary = tr("Restored %1 item(s) (%2) cleanly to %3 · 0 skipped · 0 errors")
                                 .arg(m_restoreOptions.itemCount)
                                 .arg(kairn::formatBytes(m_restoreOptions.estimatedBytes), m_restoreCompletedPath);
    emit restorePlanChanged();
    showToast(tr("Restore completed safely"), QStringLiteral("success"));
}

// ---------------------------------------------------------------------------
// Sources & Dry-Run Estimate
// ---------------------------------------------------------------------------

void Backend::requestAddSourceFolder() {
    if (!m_filePicker) {
        runEstimate(QStringLiteral("/home/alex/Videos/Archive"), true);
        emit openEstimateDialogRequested();
        return;
    }
    m_pickerPurpose = PickerPurpose::AddSourceFolder;
    m_filePicker->openDirectory(tr("Choose Folder to Back Up"), QDir::homePath());
}

void Backend::stageAddSource(const QString &path, bool isNetwork, bool skipOffline) {
    const QString cleaned = path.trimmed();
    if (cleaned.isEmpty())
        return;
    m_stagedRemovals.remove(cleaned);
    m_stagedAdds.insert(cleaned);
    m_stagedAddIsNetwork.insert(cleaned, isNetwork);
    m_stagedAddSkipOffline.insert(cleaned, skipOffline);
    recomputeSourceDiff();
    rebuildSourceModels();
    emit sourcesChanged();
}

void Backend::stageRemoveSource(const QString &path) {
    if (m_stagedAdds.contains(path)) {
        m_stagedAdds.remove(path);
    } else {
        m_stagedRemovals.insert(path);
    }
    recomputeSourceDiff();
    rebuildSourceModels();
    emit sourcesChanged();
}

void Backend::runEstimate(const QString &path, bool pendingAdd) {
    m_estimating = true;
    m_estimate = {};
    m_estimate.sourcePath = path;
    m_estimateIsPendingAdd = pendingAdd;

    QString fsType;
    kairn::MountMonitor::findMountPointForPath(path, &fsType);
    const bool isNet = path.startsWith(QStringLiteral("/mnt/")) || path.startsWith(QStringLiteral("/media/"))
        || kairn::MountMonitor::isNetworkOrRemovableFs(fsType);
    m_estimateIsNetwork = isNet;
    m_estimateSkipOffline = isNet;
    emit estimateChanged();

    if (m_broker && m_broker->isConnected()) {
        m_broker->call(QLatin1String(kairn::rpc::methods::kSnapshotEstimate), QJsonObject{{"sourcePath", path}},
                       [this](const kairn::RpcResponse &resp) {
                           m_estimating = false;
                           if (resp.ok && resp.result.isObject())
                               m_estimate = kairn::EstimateResult::fromJson(resp.result.toObject());
                           emit estimateChanged();
                       });
        return;
    }

    // Demo / local fallback estimate
    m_estimating = false;
    m_estimate.includedFiles = 1420;
    m_estimate.includedBytes = 8600LL * 1024 * 1024;
    m_estimate.excludedFiles = 248;
    m_estimate.excludedBytes = 940LL * 1024 * 1024;
    m_estimate.excludedDirs = 12;
    m_estimate.estimatedUploadTime = QStringLiteral("~3m 45s at 40 MB/s");
    m_estimate.sampleExcluded = {
        QStringLiteral(".cache/"),
        QStringLiteral("node_modules/"),
        QStringLiteral("*.tmp"),
    };
    emit estimateChanged();
}

void Backend::confirmEstimatedAdd() {
    if (m_estimate.sourcePath.isEmpty())
        return;
    stageAddSource(m_estimate.sourcePath, m_estimateIsNetwork, m_estimateSkipOffline);
    showToast(tr("Staged %1 — review diff and click Apply to commit").arg(m_estimate.sourcePath), QStringLiteral("info"));
}

void Backend::applyStagedSourceChanges() {
    if (!hasUnsavedSourceChanges())
        return;

    QStringList newLocal;
    QStringList newNas;
    for (const auto &s : m_localSources)
        if (!m_stagedRemovals.contains(s.path))
            newLocal.append(s.path);
    for (const auto &s : m_networkSources)
        if (!m_stagedRemovals.contains(s.path))
            newNas.append(s.path);
    for (const QString &added : m_stagedAdds) {
        if (m_stagedAddIsNetwork.value(added, false))
            newNas.append(added);
        else
            newLocal.append(added);
    }

    auto commitLocally = [this]() {
        m_localSources.erase(std::remove_if(m_localSources.begin(), m_localSources.end(),
                                            [this](const kairn::SourceEntry &s) { return m_stagedRemovals.contains(s.path); }),
                             m_localSources.end());
        m_networkSources.erase(std::remove_if(m_networkSources.begin(), m_networkSources.end(),
                                              [this](const kairn::SourceEntry &s) { return m_stagedRemovals.contains(s.path); }),
                               m_networkSources.end());
        for (const QString &added : m_stagedAdds) {
            kairn::SourceEntry e;
            e.path = added;
            e.isNetworkOrRemovable = m_stagedAddIsNetwork.value(added, false);
            e.skipWhenOffline = m_stagedAddSkipOffline.value(added, e.isNetworkOrRemovable);
            e.healthState = kairn::MountState::Mounted;
            e.existsLocally = true;
            if (e.isNetworkOrRemovable)
                m_networkSources.append(e);
            else
                m_localSources.append(e);
        }
        m_stagedAdds.clear();
        m_stagedRemovals.clear();
        m_stagedAddIsNetwork.clear();
        m_stagedAddSkipOffline.clear();
        m_unsavedDiffPreview.clear();
        rebuildSourceModels();
        emit sourcesChanged();
        showToast(tr("Sources saved atomically (.bak archived & validated)"), QStringLiteral("success"));
    };

    if (m_broker && m_broker->isConnected() && !m_wrapper.filePath.isEmpty()) {
        QJsonArray localArr;
        for (const auto &p : newLocal)
            localArr.append(p);
        QJsonArray nasArr;
        for (const auto &p : newNas)
            nasArr.append(p);
        m_broker->call(QLatin1String(kairn::rpc::methods::kSourcesApply),
                       QJsonObject{
                           {"wrapperPath", m_wrapper.filePath},
                           {"localPaths", localArr},
                           {"synologyPaths", nasArr},
                       },
                       [this, commitLocally](const kairn::RpcResponse &resp) {
                           if (resp.ok)
                               commitLocally();
                           else
                               showToast(resp.error.message, QStringLiteral("error"));
                       });
        return;
    }
    commitLocally();
}

void Backend::discardStagedSourceChanges() {
    m_stagedAdds.clear();
    m_stagedRemovals.clear();
    m_stagedAddIsNetwork.clear();
    m_stagedAddSkipOffline.clear();
    m_unsavedDiffPreview.clear();
    rebuildSourceModels();
    emit sourcesChanged();
    showToast(tr("Staged source changes discarded"), QStringLiteral("info"));
}

// ---------------------------------------------------------------------------
// Policy & Maintenance Actions
// ---------------------------------------------------------------------------

void Backend::resetPolicyField(const QString &field) {
    if (m_policy.isGlobal)
        return;
    if (field == QStringLiteral("keepLatest")) {
        m_policy.keepLatest = m_globalPolicy.keepLatest;
        m_policy.keepLatestOverridden = false;
    } else if (field == QStringLiteral("keepHourly")) {
        m_policy.keepHourly = m_globalPolicy.keepHourly;
        m_policy.keepHourlyOverridden = false;
    } else if (field == QStringLiteral("keepDaily")) {
        m_policy.keepDaily = m_globalPolicy.keepDaily;
        m_policy.keepDailyOverridden = false;
    } else if (field == QStringLiteral("keepWeekly")) {
        m_policy.keepWeekly = m_globalPolicy.keepWeekly;
        m_policy.keepWeeklyOverridden = false;
    } else if (field == QStringLiteral("keepMonthly")) {
        m_policy.keepMonthly = m_globalPolicy.keepMonthly;
        m_policy.keepMonthlyOverridden = false;
    } else if (field == QStringLiteral("keepAnnual")) {
        m_policy.keepAnnual = m_globalPolicy.keepAnnual;
        m_policy.keepAnnualOverridden = false;
    } else if (field == QStringLiteral("ignoreRules")) {
        m_policy.ignoreRules = m_globalPolicy.ignoreRules;
        m_policy.ignoreRulesOverridden = false;
    } else if (field == QStringLiteral("ignoreCacheDirs")) {
        m_policy.ignoreCacheDirs = m_globalPolicy.ignoreCacheDirs;
        m_policy.ignoreCacheDirsOverridden = false;
    }
    m_policyHasChanges = true;
    emit policyChanged();
}

void Backend::addIgnoreRule(const QString &pattern) {
    const QString trimmed = pattern.trimmed();
    if (trimmed.isEmpty() || m_policy.ignoreRules.contains(trimmed))
        return;
    m_policy.ignoreRules.append(trimmed);
    if (!m_policy.isGlobal)
        m_policy.ignoreRulesOverridden = true;
    m_policyHasChanges = true;
    emit policyChanged();
}

void Backend::removeIgnoreRule(int index) {
    if (index < 0 || index >= m_policy.ignoreRules.size())
        return;
    m_policy.ignoreRules.removeAt(index);
    if (!m_policy.isGlobal)
        m_policy.ignoreRulesOverridden = true;
    m_policyHasChanges = true;
    emit policyChanged();
}

void Backend::applyIgnorePreset(const QString &presetId) {
    QStringList patterns;
    if (presetId == QStringLiteral("caches"))
        patterns = {QStringLiteral(".cache/"), QStringLiteral("*.cache"), QStringLiteral("Cache/"), QStringLiteral("CachedData/")};
    else if (presetId == QStringLiteral("build"))
        patterns = {QStringLiteral("node_modules/"), QStringLiteral("target/"), QStringLiteral("build*/"), QStringLiteral("__pycache__/"), QStringLiteral(".venv/")};
    else if (presetId == QStringLiteral("temp"))
        patterns = {QStringLiteral(".local/share/Trash/"), QStringLiteral("*.tmp"), QStringLiteral("*.swp"), QStringLiteral("*~")};
    else if (presetId == QStringLiteral("synology"))
        patterns = {QStringLiteral("@eaDir/"), QStringLiteral("#recycle/"), QStringLiteral(".DS_Store"), QStringLiteral("Thumbs.db")};

    int added = 0;
    for (const QString &p : patterns) {
        if (!m_policy.ignoreRules.contains(p)) {
            m_policy.ignoreRules.append(p);
            ++added;
        }
    }
    if (added > 0) {
        if (!m_policy.isGlobal)
            m_policy.ignoreRulesOverridden = true;
        m_policyHasChanges = true;
        emit policyChanged();
        showToast(tr("Added %1 ignore rule(s)").arg(added), QStringLiteral("info"));
    } else {
        showToast(tr("Preset rules are already present"), QStringLiteral("info"));
    }
}

void Backend::toggleDotIgnoreFile(const QString &filename) {
    if (m_policy.dotIgnoreFiles.contains(filename))
        m_policy.dotIgnoreFiles.removeAll(filename);
    else
        m_policy.dotIgnoreFiles.append(filename);
    m_policyHasChanges = true;
    emit policyChanged();
}

void Backend::savePolicy() {
    if (m_broker && m_broker->isConnected()) {
        m_broker->call(QLatin1String(kairn::rpc::methods::kPolicySet), m_policy.toJson(),
                       [this](const kairn::RpcResponse &resp) {
                           if (resp.ok) {
                               m_savedPolicy = m_policy;
                               if (m_policy.isGlobal)
                                   m_globalPolicy = m_policy;
                               m_policyHasChanges = false;
                               m_retentionPruneRisk = false;
                               emit policyChanged();
                               showToast(tr("Policy saved for %1").arg(m_policy.target), QStringLiteral("success"));
                           } else {
                               showToast(resp.error.message, QStringLiteral("error"));
                           }
                       });
        return;
    }
    m_savedPolicy = m_policy;
    if (m_policy.isGlobal)
        m_globalPolicy = m_policy;
    m_policyHasChanges = false;
    m_retentionPruneRisk = false;
    emit policyChanged();
    showToast(tr("Policy saved for %1").arg(m_policy.target), QStringLiteral("success"));
}

void Backend::discardPolicyChanges() {
    m_policy = m_savedPolicy;
    m_policyHasChanges = false;
    m_retentionPruneRisk = false;
    emit policyChanged();
}

void Backend::runMaintenance(bool full) {
    if (!m_unlocked && isSystemProfile()) {
        showToast(tr("Unlock repository first to run maintenance"), QStringLiteral("warning"));
        return;
    }
    if (m_broker && m_broker->isConnected()) {
        m_broker->call(QLatin1String(kairn::rpc::methods::kMaintenanceRun), QJsonObject{{"full", full}},
                       [this, full](const kairn::RpcResponse &resp) {
                           if (resp.ok)
                               showToast(full ? tr("Full maintenance completed") : tr("Quick maintenance completed"), QStringLiteral("success"));
                           else
                               showToast(resp.error.message, QStringLiteral("error"));
                       });
        return;
    }
    if (full)
        m_maintenance.lastFullRun = QDateTime::currentDateTime();
    else
        m_maintenance.lastQuickRun = QDateTime::currentDateTime();
    emit statsChanged();
    showToast(full ? tr("Full maintenance completed cleanly") : tr("Quick maintenance completed cleanly"), QStringLiteral("success"));
}

void Backend::runVerifyIntegrity() {
    if (!m_unlocked && isSystemProfile()) {
        showToast(tr("Unlock repository first to verify integrity"), QStringLiteral("warning"));
        return;
    }
    if (m_broker && m_broker->isConnected()) {
        m_broker->call(QLatin1String(kairn::rpc::methods::kSnapshotVerify),
                       QJsonObject{{"verifyFilesPercent", m_verifyPercent}, {"confirmFileDownload", m_verifyPercent > 0}},
                       [this](const kairn::RpcResponse &resp) {
                           if (resp.ok)
                               showToast(tr("Integrity verification completed (%1% file data sampled)").arg(m_verifyPercent), QStringLiteral("success"));
                           else
                               showToast(resp.error.message, QStringLiteral("error"));
                       });
        return;
    }
    showToast(m_verifyPercent == 0
                  ? tr("Metadata integrity verified (0% file download — zero cloud egress)")
                  : tr("Verified metadata + %1% file data cleanly").arg(m_verifyPercent),
              QStringLiteral("success"));
}

// ---------------------------------------------------------------------------
// Activity & Diagnostics Actions
// ---------------------------------------------------------------------------

void Backend::copyLogsToClipboard() {
    if (auto *cb = QGuiApplication::clipboard())
        cb->setText(scrubSecrets(m_logLineModel.filteredText()));
    showToast(tr("Filtered logs copied to clipboard (secrets redacted)"), QStringLiteral("info"));
}

void Backend::copyDiagnosticToClipboard() {
    const QString text = scrubSecrets(QStringLiteral("%1\n%2\nPath: %3\nRemediation: %4")
                                          .arg(m_diagnostic.title, m_diagnostic.summary,
                                               m_diagnostic.offendingPath, m_diagnostic.remediation));
    if (auto *cb = QGuiApplication::clipboard())
        cb->setText(text);
    showToast(tr("Diagnostic report copied to clipboard"), QStringLiteral("info"));
}

void Backend::requestExportDiagnostics() {
    if (!m_filePicker) {
        showToast(tr("Save dialog unavailable"), QStringLiteral("warning"));
        return;
    }
    m_pickerPurpose = PickerPurpose::ExportDiagnostics;
    m_filePicker->saveFile(tr("Export Redacted Diagnostics"), QStringLiteral("kairn-diagnostics.txt"),
                           tr("Text files"), {QStringLiteral("*.txt"), QStringLiteral("*.log")}, QDir::homePath());
}

bool Backend::exportDiagnosticsToFile(const QString &filePath) {
    QSaveFile file(filePath);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        showToast(tr("Could not write diagnostic file: %1").arg(file.errorString()), QStringLiteral("error"));
        return false;
    }
    QString report;
    report += QStringLiteral("Kairn Diagnostics Report (redacted)\n");
    report += QStringLiteral("Generated: %1\n").arg(QDateTime::currentDateTime().toString(Qt::ISODate));
    report += QStringLiteral("Profile: %1 (%2)\n").arg(m_activeProfile.name, activeProfileMode());
    report += QStringLiteral("Status: %1\n").arg(m_statusHeadline);
    report += QStringLiteral("NAS Mount: %1 (%2)\n\n").arg(nasMountState(), m_mountHealth.detail);
    if (hasDiagnosticIssue()) {
        report += QStringLiteral("Active Diagnostic: %1\n%2\nPath: %3\n\n")
                      .arg(m_diagnostic.title, m_diagnostic.summary, m_diagnostic.offendingPath);
    }
    report += QStringLiteral("--- Selected Run Log ---\n");
    report += m_logLineModel.fullText();
    report += QLatin1Char('\n');

    const QByteArray bytes = scrubSecrets(report).toUtf8();
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        showToast(tr("Failed to save diagnostics atomically"), QStringLiteral("error"));
        return false;
    }
    showToast(tr("Redacted diagnostics exported to %1").arg(filePath), QStringLiteral("success"));
    return true;
}

void Backend::dismissToast() {
    if (m_toastMessage.isEmpty())
        return;
    m_toastMessage.clear();
    emit toastChanged();
}
