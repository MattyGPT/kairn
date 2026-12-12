#include "systemd_client.h"

#include "rpc_protocol.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QTimeZone>

#include <algorithm>

namespace kairn {

namespace {

constexpr auto kSystemdService = "org.freedesktop.systemd1";
constexpr auto kSystemdPath = "/org/freedesktop/systemd1";
constexpr auto kSystemdManagerIface = "org.freedesktop.systemd1.Manager";
constexpr auto kSystemdUnitIface = "org.freedesktop.systemd1.Unit";
constexpr auto kSystemdServiceIface = "org.freedesktop.systemd1.Service";
constexpr auto kSystemdTimerIface = "org.freedesktop.systemd1.Timer";
constexpr auto kDbusPropsIface = "org.freedesktop.DBus.Properties";

QString ioClassToString(int cls) {
    switch (cls) {
    case 1:
        return QStringLiteral("realtime");
    case 2:
        return QStringLiteral("best-effort");
    case 3:
        return QStringLiteral("idle");
    default:
        return QStringLiteral("none");
    }
}

QString formatDurationUsec(quint64 usec) {
    if (usec == 0)
        return {};
    const quint64 secs = usec / 1000000ULL;
    if (secs % 3600 == 0 && secs >= 3600)
        return QString::number(secs / 3600) + QStringLiteral("h");
    if (secs % 60 == 0 && secs >= 60)
        return QString::number(secs / 60) + QStringLiteral("m");
    return QString::number(secs) + QStringLiteral("s");
}

QDateTime fromUsecEpoch(quint64 usec) {
    if (usec == 0)
        return {};
    return QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(usec / 1000ULL), QTimeZone::utc()).toLocalTime();
}

QString dbusUnitPath(QDBusConnection &bus, const QString &unitName) {
    if (!bus.isConnected() || !validate::isValidUnitName(unitName))
        return {};
    QDBusMessage msg = QDBusMessage::createMethodCall(QLatin1String(kSystemdService), QLatin1String(kSystemdPath),
                                                      QLatin1String(kSystemdManagerIface), QStringLiteral("LoadUnit"));
    msg << unitName;
    const QDBusMessage reply = bus.call(msg, QDBus::Block, 1500);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
        return {};
    const QDBusObjectPath path = reply.arguments().first().value<QDBusObjectPath>();
    return path.path();
}

QVariantMap dbusGetAllProps(QDBusConnection &bus, const QString &objPath, const QString &iface) {
    if (!bus.isConnected() || objPath.isEmpty())
        return {};
    QDBusMessage msg = QDBusMessage::createMethodCall(QLatin1String(kSystemdService), objPath,
                                                      QLatin1String(kDbusPropsIface), QStringLiteral("GetAll"));
    msg << iface;
    const QDBusMessage reply = bus.call(msg, QDBus::Block, 1500);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
        return {};
    return qdbus_cast<QVariantMap>(reply.arguments().first());
}

QString extractFirstOnCalendarFromDbus(const QVariant &timersCalendarVar) {
    if (!timersCalendarVar.isValid() || !timersCalendarVar.canConvert<QDBusArgument>())
        return {};
    const QDBusArgument arg = timersCalendarVar.value<QDBusArgument>();
    if (arg.currentType() != QDBusArgument::ArrayType)
        return {};
    QString result;
    arg.beginArray();
    while (!arg.atEnd()) {
        arg.beginStructure();
        QString base;
        QString spec;
        quint64 nextElapse = 0;
        arg >> base >> spec >> nextElapse;
        arg.endStructure();
        if (result.isEmpty() && !spec.isEmpty())
            result = spec;
    }
    arg.endArray();
    return result;
}

QHash<QString, QString> systemctlShowProps(const QString &unitName, const QStringList &props) {
    QHash<QString, QString> out;
    if (!validate::isValidUnitName(unitName))
        return out;
    QStringList args{QStringLiteral("show"), unitName, QStringLiteral("--no-pager")};
    for (const QString &p : props) {
        args << QStringLiteral("-p") << p;
    }
    QProcess proc;
    proc.start(QStringLiteral("/usr/bin/systemctl"), args);
    if (!proc.waitForFinished(3000) || proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0)
        return out;
    const QString text = QString::fromUtf8(proc.readAllStandardOutput());
    for (const QString &line : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const qsizetype eq = line.indexOf(QLatin1Char('='));
        if (eq > 0)
            out.insert(line.left(eq), line.mid(eq + 1));
    }
    return out;
}

QDateTime parseSystemdHumanTimestamp(const QString &str) {
    const QString s = str.trimmed();
    if (s.isEmpty() || s == QStringLiteral("n/a"))
        return {};
    // Example: "Sat 2026-12-12 07:44:20 EST"
    static const QRegularExpression re(QStringLiteral(R"((\d{4}-\d{2}-\d{2}\s+\d{2}:\d{2}:\d{2})(?:\s+(\S+))?)"));
    const QRegularExpressionMatch m = re.match(s);
    if (!m.hasMatch())
        return {};
    QDateTime dt = QDateTime::fromString(m.captured(1), QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    if (dt.isValid() && !m.captured(2).isEmpty()) {
        const QString tz = m.captured(2);
        if (tz == QStringLiteral("UTC") || tz == QStringLiteral("GMT")) {
            dt.setTimeZone(QTimeZone::utc());
        } else {
            const QTimeZone qtz(tz.toUtf8());
            if (qtz.isValid())
                dt.setTimeZone(qtz);
        }
    }
    return dt;
}

QString extractJournalMessage(const QJsonObject &obj) {
    const QJsonValue msg = obj.value(QStringLiteral("MESSAGE"));
    if (msg.isString())
        return msg.toString();
    if (msg.isArray()) {
        const QJsonArray arr = msg.toArray();
        QByteArray bytes;
        bytes.reserve(arr.size());
        for (const QJsonValue &v : arr)
            bytes.append(static_cast<char>(v.toInt() & 0xff));
        return QString::fromUtf8(bytes);
    }
    return {};
}

QDateTime extractJournalTimestamp(const QJsonObject &obj) {
    const QString tsStr = obj.value(QStringLiteral("__REALTIME_TIMESTAMP")).toString();
    bool ok = false;
    const quint64 usec = tsStr.toULongLong(&ok);
    if (ok && usec > 0)
        return fromUsecEpoch(usec);
    return {};
}

bool isSafeDelayExpr(const QString &delay) {
    if (delay.isEmpty())
        return true;
    if (delay.size() > 64 || delay.startsWith(QLatin1Char('-')) || validate::hasControlChars(delay))
        return false;
    static const QRegularExpression re(QStringLiteral(R"(^[0-9A-Za-z. ]+$)"));
    return re.match(delay).hasMatch();
}

} // namespace

SystemdClient::SystemdClient(QObject *parent) : QObject(parent) {}

SystemdClient::~SystemdClient() { stopWatching(); }

SystemdStatus SystemdClient::queryStatus(const QString &serviceName, const QString &timerName) const {
    SystemdStatus status;
    status.serviceName = serviceName;
    status.timerName = timerName;

    bool gotServiceViaDbus = false;
    bool gotTimerViaDbus = false;

    QDBusConnection bus = QDBusConnection::systemBus();
    if (bus.isConnected()) {
        if (validate::isValidUnitName(serviceName)) {
            const QString svcPath = dbusUnitPath(bus, serviceName);
            const QVariantMap unitProps = dbusGetAllProps(bus, svcPath, QLatin1String(kSystemdUnitIface));
            const QVariantMap svcProps = dbusGetAllProps(bus, svcPath, QLatin1String(kSystemdServiceIface));
            if (!unitProps.isEmpty()) {
                gotServiceViaDbus = true;
                const QString loadState = unitProps.value(QStringLiteral("LoadState")).toString();
                if (loadState != QStringLiteral("not-found"))
                    status.available = true;
                status.serviceActiveState = unitProps.value(QStringLiteral("ActiveState")).toString();
                status.serviceSubState = unitProps.value(QStringLiteral("SubState")).toString();
            }
            if (!svcProps.isEmpty()) {
                status.serviceResult = svcProps.value(QStringLiteral("Result")).toString();
                status.lastTriggerTime = fromUsecEpoch(svcProps.value(QStringLiteral("ExecMainStartTimestamp")).toULongLong());
                status.lastFinishTime = fromUsecEpoch(svcProps.value(QStringLiteral("ExecMainExitTimestamp")).toULongLong());
                status.niceLevel = svcProps.value(QStringLiteral("Nice")).toInt();
                status.ioSchedulingClass = ioClassToString(svcProps.value(QStringLiteral("IOSchedulingClass")).toInt());
            }
        }

        if (validate::isValidUnitName(timerName)) {
            const QString timerPath = dbusUnitPath(bus, timerName);
            const QVariantMap unitProps = dbusGetAllProps(bus, timerPath, QLatin1String(kSystemdUnitIface));
            const QVariantMap timerProps = dbusGetAllProps(bus, timerPath, QLatin1String(kSystemdTimerIface));
            if (!unitProps.isEmpty()) {
                gotTimerViaDbus = true;
                const QString loadState = unitProps.value(QStringLiteral("LoadState")).toString();
                if (loadState != QStringLiteral("not-found"))
                    status.available = true;
                status.timerActiveState = unitProps.value(QStringLiteral("ActiveState")).toString();
                const QString ufs = unitProps.value(QStringLiteral("UnitFileState")).toString();
                status.timerEnabled = (ufs == QStringLiteral("enabled") || ufs == QStringLiteral("enabled-runtime"));
                status.timerPaused = !status.timerEnabled || status.timerActiveState != QStringLiteral("active");
            }
            if (!timerProps.isEmpty()) {
                status.persistent = timerProps.value(QStringLiteral("Persistent")).toBool();
                status.randomizedDelay =
                    formatDurationUsec(timerProps.value(QStringLiteral("RandomizedDelayUSec")).toULongLong());
                const QDateTime nextRt =
                    fromUsecEpoch(timerProps.value(QStringLiteral("NextElapseUSecRealtime")).toULongLong());
                if (nextRt.isValid())
                    status.nextRunTime = nextRt;
                if (!status.lastTriggerTime.isValid()) {
                    status.lastTriggerTime =
                        fromUsecEpoch(timerProps.value(QStringLiteral("LastTriggerUSec")).toULongLong());
                }
                status.onCalendar = extractFirstOnCalendarFromDbus(timerProps.value(QStringLiteral("TimersCalendar")));
            }
        }
    }

    // Fallback to `systemctl show` when D-Bus is unavailable or didn't populate fields.
    if (!gotServiceViaDbus && validate::isValidUnitName(serviceName)) {
        const auto p = systemctlShowProps(serviceName,
                                          {QStringLiteral("LoadState"), QStringLiteral("ActiveState"),
                                           QStringLiteral("SubState"), QStringLiteral("Result"),
                                           QStringLiteral("ExecMainStartTimestamp"),
                                           QStringLiteral("ExecMainExitTimestamp"), QStringLiteral("Nice"),
                                           QStringLiteral("IOSchedulingClass")});
        if (!p.isEmpty()) {
            if (p.value(QStringLiteral("LoadState")) != QStringLiteral("not-found"))
                status.available = true;
            status.serviceActiveState = p.value(QStringLiteral("ActiveState"));
            status.serviceSubState = p.value(QStringLiteral("SubState"));
            status.serviceResult = p.value(QStringLiteral("Result"));
            status.lastTriggerTime = parseSystemdHumanTimestamp(p.value(QStringLiteral("ExecMainStartTimestamp")));
            status.lastFinishTime = parseSystemdHumanTimestamp(p.value(QStringLiteral("ExecMainExitTimestamp")));
            status.niceLevel = p.value(QStringLiteral("Nice")).toInt();
            status.ioSchedulingClass = ioClassToString(p.value(QStringLiteral("IOSchedulingClass")).toInt());
        }
    }

    if ((!gotTimerViaDbus || status.onCalendar.isEmpty()) && validate::isValidUnitName(timerName)) {
        const auto p = systemctlShowProps(timerName,
                                          {QStringLiteral("LoadState"), QStringLiteral("ActiveState"),
                                           QStringLiteral("UnitFileState"), QStringLiteral("TimersCalendar"),
                                           QStringLiteral("NextElapseUSecRealtime"), QStringLiteral("LastTriggerUSec"),
                                           QStringLiteral("RandomizedDelayUSec"), QStringLiteral("Persistent")});
        if (!p.isEmpty()) {
            if (!gotTimerViaDbus) {
                if (p.value(QStringLiteral("LoadState")) != QStringLiteral("not-found"))
                    status.available = true;
                status.timerActiveState = p.value(QStringLiteral("ActiveState"));
                const QString ufs = p.value(QStringLiteral("UnitFileState"));
                status.timerEnabled = (ufs == QStringLiteral("enabled") || ufs == QStringLiteral("enabled-runtime"));
                status.timerPaused = !status.timerEnabled || status.timerActiveState != QStringLiteral("active");
                status.persistent = (p.value(QStringLiteral("Persistent")) == QStringLiteral("yes"));
                status.randomizedDelay = p.value(QStringLiteral("RandomizedDelayUSec"));
                status.nextRunTime = parseSystemdHumanTimestamp(p.value(QStringLiteral("NextElapseUSecRealtime")));
                if (!status.lastTriggerTime.isValid())
                    status.lastTriggerTime = parseSystemdHumanTimestamp(p.value(QStringLiteral("LastTriggerUSec")));
            }
            if (status.onCalendar.isEmpty()) {
                static const QRegularExpression calRe(QStringLiteral(R"(OnCalendar=([^;\}]+))"));
                const auto m = calRe.match(p.value(QStringLiteral("TimersCalendar")));
                if (m.hasMatch())
                    status.onCalendar = m.captured(1).trimmed();
            }
        }
    }

    if (status.lastTriggerTime.isValid() && status.lastFinishTime.isValid())
        status.lastDurationSec = qMax<qint64>(0, status.lastTriggerTime.secsTo(status.lastFinishTime));

    if (!status.onCalendar.isEmpty()) {
        QStringList previews;
        if (validateCalendarExpression(status.onCalendar, &previews))
            status.nextRunPreviews = previews;
    }

    return status;
}

QList<BackupRun> SystemdClient::queryRuns(const QString &serviceName, int limit) const {
    if (!validate::isValidUnitName(serviceName) || limit <= 0)
        return {};

    const int maxLines = qBound(200, limit * 80, 10000);
    QProcess proc;
    proc.start(QStringLiteral("/usr/bin/journalctl"),
               {QStringLiteral("-u"), serviceName, QStringLiteral("-o"), QStringLiteral("json"),
                QStringLiteral("--no-pager"), QStringLiteral("-n"), QString::number(maxLines)});
    if (!proc.waitForFinished(5000) || proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0)
        return {};

    QList<BackupRun> runs = parseJournalJsonLines(proc.readAllStandardOutput());
    if (runs.size() > limit)
        runs.resize(limit);
    return runs;
}

QList<BackupRun> SystemdClient::parseJournalJsonLines(const QByteArray &jsonl) {
    struct RunAccum {
        BackupRun run;
        QStringList logLines;
        QStringList snapshottedPaths;
        bool sawStart = false;
        bool sawDeactivatedSuccess = false;
        bool sawFinished = false;
        bool sawFailed = false;
        bool sawCancelled = false;
        bool sawNasOffline = false;
        bool sawWarning = false;
        QString firstErrorLine;
    };

    QHash<QString, int> indexById;
    QList<RunAccum> accums;

    static const QRegularExpression snapPathRe(QStringLiteral(R"(^Snapshotting\s+(?:[^:\s]+:)?(.+?)\s*\.\.\.$)"));
    static const QRegularExpression failedExitRe(
        QStringLiteral(R"(Failed with result|Main process exited, code=exited, status=[1-9])"));

    const QList<QByteArray> rawLines = jsonl.split('\n');
    for (const QByteArray &rawLine : rawLines) {
        const QByteArray trimmed = rawLine.trimmed();
        if (trimmed.isEmpty())
            continue;

        QJsonParseError err;
        const QJsonDocument doc = QJsonDocument::fromJson(trimmed, &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject())
            continue;

        const QJsonObject obj = doc.object();
        QString invId = obj.value(QStringLiteral("_SYSTEMD_INVOCATION_ID")).toString();
        if (invId.isEmpty())
            invId = obj.value(QStringLiteral("INVOCATION_ID")).toString();
        if (invId.isEmpty())
            invId = QStringLiteral("unscoped");

        int idx = indexById.value(invId, -1);
        if (idx < 0) {
            RunAccum acc;
            acc.run.id = invId;
            acc.run.trigger = QStringLiteral("scheduled");
            idx = accums.size();
            accums.append(acc);
            indexById.insert(invId, idx);
        }

        RunAccum &acc = accums[idx];
        const QDateTime ts = extractJournalTimestamp(obj);
        if (ts.isValid()) {
            if (!acc.run.startTime.isValid() || ts < acc.run.startTime)
                acc.run.startTime = ts;
            if (!acc.run.endTime.isValid() || ts > acc.run.endTime)
                acc.run.endTime = ts;
        }

        const QString msg = extractJournalMessage(obj);
        if (msg.isEmpty())
            continue;

        const QString tsPrefix = ts.isValid() ? (ts.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) + QLatin1Char(' '))
                                              : QString();
        acc.logLines.append(tsPrefix + msg);

        const QString jobResult = obj.value(QStringLiteral("JOB_RESULT")).toString();
        const int priority = obj.value(QStringLiteral("PRIORITY")).toString(QStringLiteral("6")).toInt();

        if (msg.startsWith(QStringLiteral("Starting ")))
            acc.sawStart = true;

        if (const auto m = snapPathRe.match(msg); m.hasMatch()) {
            const QString path = m.captured(1).trimmed();
            if (!path.isEmpty() && !acc.snapshottedPaths.contains(path))
                acc.snapshottedPaths.append(path);
        }

        if (msg.contains(QStringLiteral("unreachable; backing up local paths only"), Qt::CaseInsensitive)
            || msg.contains(QStringLiteral("NAS offline"), Qt::CaseInsensitive)) {
            acc.sawNasOffline = true;
        }

        if (msg.startsWith(QStringLiteral("WARN:")) || msg.contains(QStringLiteral("WARNING:"), Qt::CaseSensitive))
            acc.sawWarning = true;

        if (msg.startsWith(QStringLiteral("ERROR:")) || priority <= 3 || jobResult == QStringLiteral("failed")
            || failedExitRe.match(msg).hasMatch()) {
            acc.sawFailed = true;
            ++acc.run.errorCount;
            if (acc.firstErrorLine.isEmpty())
                acc.firstErrorLine = msg;
        }

        if (jobResult == QStringLiteral("canceled") || msg.contains(QStringLiteral("Cancelled"), Qt::CaseInsensitive))
            acc.sawCancelled = true;

        if (msg.contains(QStringLiteral("Deactivated successfully")))
            acc.sawDeactivatedSuccess = true;
        if (msg.startsWith(QStringLiteral("Finished ")) || jobResult == QStringLiteral("done"))
            acc.sawFinished = true;
    }

    QList<BackupRun> result;
    result.reserve(accums.size());

    for (RunAccum &acc : accums) {
        BackupRun &run = acc.run;
        if (run.startTime.isValid() && run.endTime.isValid())
            run.durationSec = qMax<qint64>(0, run.startTime.secsTo(run.endTime));
        run.logText = acc.logLines.join(QLatin1Char('\n'));

        if (acc.sawCancelled) {
            run.outcome = QStringLiteral("cancelled");
        } else if (acc.sawFailed) {
            run.outcome = QStringLiteral("failed");
        } else if (acc.sawDeactivatedSuccess || acc.sawFinished) {
            if (acc.sawWarning)
                run.outcome = QStringLiteral("warning");
            else if (acc.sawNasOffline)
                run.outcome = QStringLiteral("success_nas_offline");
            else
                run.outcome = QStringLiteral("success");
        } else if (acc.sawStart) {
            run.outcome = QStringLiteral("running");
        } else if (acc.sawNasOffline) {
            run.outcome = QStringLiteral("success_nas_offline");
        } else {
            run.outcome = QStringLiteral("success");
        }

        if (!acc.firstErrorLine.isEmpty()) {
            run.summary = acc.firstErrorLine;
        } else if (!acc.snapshottedPaths.isEmpty()) {
            const QString pathsSummary = acc.snapshottedPaths.join(QStringLiteral(", "));
            if (run.outcome == QStringLiteral("success_nas_offline"))
                run.summary = QStringLiteral("Backed up %1 (NAS offline, skipped safely)").arg(pathsSummary);
            else
                run.summary = QStringLiteral("Backed up %1").arg(pathsSummary);
        } else if (run.outcome == QStringLiteral("running")) {
            run.summary = QStringLiteral("Backup in progress");
        } else {
            run.summary = acc.logLines.isEmpty() ? QString() : acc.logLines.last();
        }

        result.append(run);
    }

    std::sort(result.begin(), result.end(), [](const BackupRun &a, const BackupRun &b) {
        return a.startTime > b.startTime;
    });

    return result;
}

DiagnosticIssue SystemdClient::classifyFailure(const QString &logText, const QDateTime &timestamp) {
    DiagnosticIssue issue;
    issue.timestamp = timestamp.isValid() ? timestamp : QDateTime::currentDateTimeUtc();

    const QString text = logText.trimmed();
    if (text.isEmpty()) {
        issue.category = DiagnosticCategory::None;
        issue.severity = QStringLiteral("info");
        return issue;
    }

    // 1. Missing NAS Subpath (highest priority — specific wrapper error)
    static const QRegularExpression nasMissingRe(
        QStringLiteral(R"((?:Expected\s+Synology\s+backup\s+path\s+is\s+missing|backup\s+path\s+is\s+missing)\s*:\s*([^\r\n]+))"),
        QRegularExpression::CaseInsensitiveOption);
    if (const auto m = nasMissingRe.match(text); m.hasMatch()) {
        issue.category = DiagnosticCategory::MissingNasSubpath;
        issue.severity = QStringLiteral("error");
        issue.offendingPath = m.captured(1).trimmed();
        issue.title = QStringLiteral("Missing NAS Backup Folder");
        issue.summary = QStringLiteral("The Synology mount is online, but the configured backup path '%1' does not exist.")
                            .arg(issue.offendingPath);
        issue.remediation = QStringLiteral(
            "Verify the folder on the NAS share (it may have been renamed or moved), or update Sources to remove/fix it.");
        return issue;
    }

    // 2. Disk Full
    static const QRegularExpression diskFullRe(
        QStringLiteral(R"(no space left on device|ENOSPC|disk full|quota exceeded)"),
        QRegularExpression::CaseInsensitiveOption);
    if (diskFullRe.match(text).hasMatch()) {
        issue.category = DiagnosticCategory::DiskFull;
        issue.severity = QStringLiteral("error");
        issue.title = QStringLiteral("Disk or Cache Full");
        issue.summary = QStringLiteral("Backup or cache write failed because the target filesystem ran out of space.");
        issue.remediation = QStringLiteral("Free local disk space (check /var/cache/kopia and /tmp) or verify remote storage quota.");
        return issue;
    }

    // 3. Repository Lock
    static const QRegularExpression lockRe(
        QStringLiteral(R"(repository is locked|cannot acquire lock|exclusive lock|maintenance lock|lock.*already held)"),
        QRegularExpression::CaseInsensitiveOption);
    if (lockRe.match(text).hasMatch()) {
        issue.category = DiagnosticCategory::RepoLocked;
        issue.severity = QStringLiteral("warning");
        issue.title = QStringLiteral("Repository Locked");
        issue.summary = QStringLiteral("Another Kopia backup or maintenance process currently holds the repository lock.");
        issue.remediation = QStringLiteral("Wait for the active operation to complete, then retry the backup.");
        return issue;
    }

    // 4. Permission Denied
    static const QRegularExpression permRe(
        QStringLiteral(R"(permission denied|operation not permitted|\bEACCES\b|\bEPERM\b|access denied)"),
        QRegularExpression::CaseInsensitiveOption);
    if (permRe.match(text).hasMatch()) {
        issue.category = DiagnosticCategory::PermissionDenied;
        issue.severity = QStringLiteral("error");
        issue.title = QStringLiteral("Permission Denied");
        issue.summary = QStringLiteral("Kopia encountered files, directories, or credentials it lacked permission to access.");
        static const QRegularExpression pathRe(QStringLiteral(R"((/[A-Za-z0-9_./ -]+):?\s*(?:permission denied|operation not permitted))"),
                                               QRegularExpression::CaseInsensitiveOption);
        if (const auto pm = pathRe.match(text); pm.hasMatch())
            issue.offendingPath = pm.captured(1).trimmed();
        issue.remediation = QStringLiteral("Check file ownership/permissions or verify S3/IDrive e2 credentials.");
        return issue;
    }

    // 5. Network / S3 Unreachable
    static const QRegularExpression netRe(
        QStringLiteral(R"(dial tcp|no such host|i/o timeout|connection refused|network is unreachable|TLS handshake timeout|temporary failure in name resolution|could not connect to storage|connection reset by peer|idrivee2|s3.*timeout)"),
        QRegularExpression::CaseInsensitiveOption);
    if (netRe.match(text).hasMatch()) {
        issue.category = DiagnosticCategory::NetworkUnreachable;
        issue.severity = QStringLiteral("error");
        issue.title = QStringLiteral("Network or Cloud Storage Unreachable");
        issue.summary = QStringLiteral("Kopia could not reach the remote backup repository (network/DNS/S3 endpoint error).");
        issue.remediation = QStringLiteral("Check your internet connection and DNS, then retry once online.");
        return issue;
    }

    // 6. Config / Repository Invalid
    static const QRegularExpression cfgRe(
        QStringLiteral(R"(repository is not connected|failed to open repository|invalid password|wrong password|cannot parse config|invalid repository config)"),
        QRegularExpression::CaseInsensitiveOption);
    if (cfgRe.match(text).hasMatch()) {
        issue.category = DiagnosticCategory::ConfigInvalid;
        issue.severity = QStringLiteral("error");
        issue.title = QStringLiteral("Repository Configuration Error");
        issue.summary = QStringLiteral("Kopia could not open the configured repository or decrypt its configuration.");
        issue.remediation = QStringLiteral("Verify the repository configuration file path and password.");
        return issue;
    }

    // 7. Unknown failure
    issue.category = DiagnosticCategory::Unknown;
    issue.severity = QStringLiteral("error");
    issue.title = QStringLiteral("Backup Failed");
    issue.summary = QStringLiteral("The backup exited with an unclassified error. Inspect the full run log for details.");
    issue.remediation = QStringLiteral("Review the run log in Activity & Diagnostics or export redacted diagnostics.");
    return issue;
}

QString SystemdClient::generateTimerDropIn(const QString &onCalendar, const QString &randomizedDelay, bool persistent) {
    QString out;
    out += QStringLiteral("# Managed by Kairn — overrides schedule without modifying the base timer unit.\n");
    out += QStringLiteral("[Timer]\n");
    // Reset base OnCalendar= before specifying the replacement expression.
    out += QStringLiteral("OnCalendar=\n");
    out += QStringLiteral("OnCalendar=%1\n").arg(onCalendar.trimmed());
    if (!randomizedDelay.trimmed().isEmpty())
        out += QStringLiteral("RandomizedDelaySec=%1\n").arg(randomizedDelay.trimmed());
    out += QStringLiteral("Persistent=%1\n").arg(persistent ? QStringLiteral("true") : QStringLiteral("false"));
    return out;
}

bool SystemdClient::validateCalendarExpression(const QString &expr, QStringList *nextRuns, QString *error) {
    const QString trimmed = expr.trimmed();
    if (!validate::isValidCalendarExpr(trimmed)) {
        if (error)
            *error = QStringLiteral("Invalid calendar expression syntax or forbidden characters.");
        return false;
    }

    QProcess proc;
    proc.start(QStringLiteral("/usr/bin/systemd-analyze"),
               {QStringLiteral("calendar"), QStringLiteral("--iterations=5"), QStringLiteral("--"), trimmed});
    if (!proc.waitForFinished(4000)) {
        proc.kill();
        proc.waitForFinished(500);
        if (error)
            *error = QStringLiteral("Timed out validating calendar expression with systemd-analyze.");
        return false;
    }

    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        if (error)
            *error = QString::fromUtf8(proc.readAllStandardError()).trimmed();
        return false;
    }

    if (nextRuns) {
        nextRuns->clear();
        const QString stdoutText = QString::fromUtf8(proc.readAllStandardOutput());
        static const QRegularExpression iterRe(QStringLiteral(R"(^\s*(?:Next elapse|Iteration #\d+):\s*(.+)$)"));
        for (const QString &line : stdoutText.split(QLatin1Char('\n'))) {
            const auto m = iterRe.match(line);
            if (m.hasMatch())
                nextRuns->append(m.captured(1).trimmed());
        }
    }

    return true;
}

bool SystemdClient::applyTimerDropInAtomically(const QString &timerName, const QString &onCalendar,
                                               const QString &randomizedDelay, bool persistent,
                                               const QString &dropInDirOverride, QString *error) {
    if (!validate::isValidUnitName(timerName) || !timerName.endsWith(QStringLiteral(".timer"))) {
        if (error)
            *error = QStringLiteral("Invalid systemd timer unit name: ") + timerName;
        return false;
    }

    if (!validateCalendarExpression(onCalendar, nullptr, error))
        return false;

    if (!isSafeDelayExpr(randomizedDelay.trimmed())) {
        if (error)
            *error = QStringLiteral("Invalid RandomizedDelaySec value: ") + randomizedDelay;
        return false;
    }

    const QString dropInContent = generateTimerDropIn(onCalendar, randomizedDelay, persistent);

    // Pre-validate drop-in syntax via `systemd-analyze verify` using a temporary synthetic unit pair
    // so invalid values (like bogus RandomizedDelaySec) are rejected BEFORE touching the target dir.
    {
        QTemporaryDir verifyDir;
        if (!verifyDir.isValid()) {
            if (error)
                *error = QStringLiteral("Could not create temporary verification directory.");
            return false;
        }
        const QString baseName = timerName.left(timerName.size() - 6); // strip ".timer"
        const QString synthService = verifyDir.filePath(baseName + QStringLiteral(".service"));
        const QString synthTimer = verifyDir.filePath(timerName);
        const QString synthDropInDir = verifyDir.filePath(timerName + QStringLiteral(".d"));
        QDir().mkpath(synthDropInDir);

        QFile sf(synthService);
        if (sf.open(QIODevice::WriteOnly)) {
            sf.write("[Unit]\nDescription=Kairn Verify\n[Service]\nType=oneshot\nExecStart=/bin/true\n");
            sf.close();
        }
        QFile tf(synthTimer);
        if (tf.open(QIODevice::WriteOnly)) {
            tf.write("[Unit]\nDescription=Kairn Verify Timer\n[Timer]\nOnCalendar=daily\n");
            tf.close();
        }
        QFile df(synthDropInDir + QStringLiteral("/kairn-override.conf"));
        if (df.open(QIODevice::WriteOnly)) {
            df.write(dropInContent.toUtf8());
            df.close();
        }

        QProcess verifyProc;
        verifyProc.start(QStringLiteral("/usr/bin/systemd-analyze"), {QStringLiteral("verify"), synthTimer});
        if (!verifyProc.waitForFinished(5000)) {
            verifyProc.kill();
            verifyProc.waitForFinished(500);
            if (error)
                *error = QStringLiteral("Timed out running systemd-analyze verify.");
            return false;
        }
        const QString verifyErr = QString::fromUtf8(verifyProc.readAllStandardError()).trimmed();
        // Check exit status and any fatal parse errors in kairn-override.conf.
        if (verifyProc.exitStatus() != QProcess::NormalExit || verifyProc.exitCode() != 0
            || verifyErr.contains(QStringLiteral("Failed to parse"), Qt::CaseInsensitive)
            || verifyErr.contains(QStringLiteral("Unknown key"), Qt::CaseInsensitive)) {
            if (error)
                *error = verifyErr.isEmpty() ? QStringLiteral("systemd-analyze verify failed.") : verifyErr;
            return false;
        }
    }

    const QString dropInDir = dropInDirOverride.isEmpty()
        ? (QStringLiteral("/etc/systemd/system/") + timerName + QStringLiteral(".d"))
        : dropInDirOverride;

    if (!QDir().mkpath(dropInDir)) {
        if (error)
            *error = QStringLiteral("Failed to create drop-in directory: ") + dropInDir;
        return false;
    }

    const QString targetPath = dropInDir + QStringLiteral("/kairn-override.conf");

    // Capture previous content for rollback if reload fails.
    const bool hadPrevious = QFile::exists(targetPath);
    QByteArray previousBytes;
    if (hadPrevious) {
        QFile prev(targetPath);
        if (prev.open(QIODevice::ReadOnly))
            previousBytes = prev.readAll();
    }

    auto rollback = [&] {
        if (hadPrevious) {
            QSaveFile rb(targetPath);
            rb.setDirectWriteFallback(false);
            if (rb.open(QIODevice::WriteOnly) && rb.write(previousBytes) == previousBytes.size())
                rb.commit();
        } else {
            QFile::remove(targetPath);
        }
    };

    const QByteArray bytes = dropInContent.toUtf8();
    QSaveFile save(targetPath);
    save.setDirectWriteFallback(false);
    if (!save.open(QIODevice::WriteOnly) || save.write(bytes) != bytes.size() || !save.commit()) {
        if (error)
            *error = QStringLiteral("Failed to atomically write '%1': %2").arg(targetPath, save.errorString());
        return false;
    }

    // Only invoke `systemctl daemon-reload` when editing the live system directory (not test overrides).
    if (dropInDirOverride.isEmpty()) {
        QProcess reload;
        reload.start(QStringLiteral("/usr/bin/systemctl"), {QStringLiteral("daemon-reload")});
        if (!reload.waitForFinished(5000) || reload.exitStatus() != QProcess::NormalExit || reload.exitCode() != 0) {
            rollback();
            if (error) {
                const QString stderrStr = QString::fromUtf8(reload.readAllStandardError()).trimmed();
                *error = QStringLiteral("systemctl daemon-reload failed (%1); rolled back.").arg(stderrStr);
            }
            return false;
        }
    }

    return true;
}

void SystemdClient::startWatching(const QString &serviceName, const QString &timerName) {
    stopWatching();
    m_serviceName = serviceName;
    m_timerName = timerName;

    QDBusConnection bus = QDBusConnection::systemBus();
    if (bus.isConnected()) {
        if (validate::isValidUnitName(serviceName)) {
            m_serviceObjectPath = dbusUnitPath(bus, serviceName);
            if (!m_serviceObjectPath.isEmpty()) {
                bus.connect(QLatin1String(kSystemdService), m_serviceObjectPath, QLatin1String(kDbusPropsIface),
                            QStringLiteral("PropertiesChanged"), this, SLOT(onUnitPropertiesChanged()));
            }
        }
        if (validate::isValidUnitName(timerName)) {
            m_timerObjectPath = dbusUnitPath(bus, timerName);
            if (!m_timerObjectPath.isEmpty()) {
                bus.connect(QLatin1String(kSystemdService), m_timerObjectPath, QLatin1String(kDbusPropsIface),
                            QStringLiteral("PropertiesChanged"), this, SLOT(onUnitPropertiesChanged()));
            }
        }
    }

    if (validate::isValidUnitName(serviceName)) {
        m_journalBuffer.clear();
        m_journalProcess = new QProcess(this);
        connect(m_journalProcess, &QProcess::readyReadStandardOutput, this, &SystemdClient::onJournalReadyRead);
        m_journalProcess->start(QStringLiteral("/usr/bin/journalctl"),
                                {QStringLiteral("-u"), serviceName, QStringLiteral("-f"), QStringLiteral("-n"),
                                 QStringLiteral("0"), QStringLiteral("-o"), QStringLiteral("json")});
    }
}

void SystemdClient::stopWatching() {
    QDBusConnection bus = QDBusConnection::systemBus();
    if (bus.isConnected()) {
        if (!m_serviceObjectPath.isEmpty()) {
            bus.disconnect(QLatin1String(kSystemdService), m_serviceObjectPath, QLatin1String(kDbusPropsIface),
                           QStringLiteral("PropertiesChanged"), this, SLOT(onUnitPropertiesChanged()));
            m_serviceObjectPath.clear();
        }
        if (!m_timerObjectPath.isEmpty()) {
            bus.disconnect(QLatin1String(kSystemdService), m_timerObjectPath, QLatin1String(kDbusPropsIface),
                           QStringLiteral("PropertiesChanged"), this, SLOT(onUnitPropertiesChanged()));
            m_timerObjectPath.clear();
        }
    }

    if (m_journalProcess) {
        m_journalProcess->disconnect(this);
        m_journalProcess->kill();
        m_journalProcess->waitForFinished(500);
        m_journalProcess->deleteLater();
        m_journalProcess = nullptr;
    }
    m_journalBuffer.clear();
}

void SystemdClient::onUnitPropertiesChanged() {
    if (!m_serviceName.isEmpty() || !m_timerName.isEmpty())
        emit statusChanged(queryStatus(m_serviceName, m_timerName));
}

void SystemdClient::onJournalReadyRead() {
    if (!m_journalProcess)
        return;
    m_journalBuffer.append(m_journalProcess->readAllStandardOutput());
    while (true) {
        const qsizetype nl = m_journalBuffer.indexOf('\n');
        if (nl < 0)
            break;
        const QByteArray line = m_journalBuffer.left(nl).trimmed();
        m_journalBuffer.remove(0, nl + 1);
        if (line.isEmpty())
            continue;

        QJsonParseError err;
        const QJsonDocument doc = QJsonDocument::fromJson(line, &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject())
            continue;
        const QJsonObject obj = doc.object();
        const QString msg = extractJournalMessage(obj);
        if (msg.isEmpty())
            continue;
        const QDateTime ts = extractJournalTimestamp(obj);
        const QString formatted = ts.isValid()
            ? (ts.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) + QLatin1Char(' ') + msg)
            : msg;
        emit liveLogLine(formatted);
    }
}

} // namespace kairn
