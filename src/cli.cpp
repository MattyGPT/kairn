#include "cli.h"

#include "backend.h"
#include "core/mount_monitor.h"
#include "core/profile_store.h"
#include "core/systemd_client.h"
#include "core/types.h"
#include "core/wrapper_config.h"
#include "models.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>
#include <QTimer>

namespace kairn {

namespace {

QString extractFlagValue(const QStringList &args, const QString &prefix) {
    for (int i = 0; i < args.size(); ++i) {
        if (args[i].startsWith(prefix + QLatin1Char('=')))
            return args[i].mid(prefix.size() + 1);
        if (args[i] == prefix && i + 1 < args.size())
            return args[i + 1];
    }
    return {};
}

QString findSubcommand(const QStringList &args) {
    for (int i = 1; i < args.size(); ++i) {
        const QString &a = args[i];
        if (a.startsWith(QLatin1Char('-'))) {
            if (a == QStringLiteral("--demo-state") || a == QStringLiteral("--page")
                || a == QStringLiteral("--dialog") || a == QStringLiteral("--limit")) {
                ++i;
            }
            continue;
        }
        return a;
    }
    return {};
}

void writeOut(const QString &text, QString *captured) {
    if (captured) {
        *captured += text;
    } else {
        QTextStream out(stdout);
        out << text;
        out.flush();
    }
}

} // namespace

bool shouldRunHeadless(int argc, char *argv[]) {
    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == QStringLiteral("--help") || arg == QStringLiteral("-h") || arg == QStringLiteral("--version")
            || arg == QStringLiteral("-v") || arg == QStringLiteral("status") || arg == QStringLiteral("profiles")
            || arg == QStringLiteral("runs")) {
            return true;
        }
    }
    return false;
}

int runCli(const QStringList &arguments, QString *capturedOutput) {
    const QString appName = QCoreApplication::applicationName().isEmpty()
        ? QStringLiteral("kairn")
        : QCoreApplication::applicationName();
    const QString appVer = QCoreApplication::applicationVersion().isEmpty()
        ? QStringLiteral("0.1.0")
        : QCoreApplication::applicationVersion();

    if (arguments.contains(QStringLiteral("--version")) || arguments.contains(QStringLiteral("-v"))) {
        writeOut(QStringLiteral("%1 %2\n").arg(appName, appVer), capturedOutput);
        return 0;
    }

    if (arguments.contains(QStringLiteral("--help")) || arguments.contains(QStringLiteral("-h"))) {
        const QString help = QStringLiteral(
            "Kairn — Kopia Backup & Restore Manager (%1)\n\n"
            "Usage:\n"
            "  kairn [options]                     Launch GUI\n"
            "  kairn status [--json] [--demo]      Show active profile, schedule, and mount health\n"
            "  kairn profiles [--json] [--demo]    List discovered and saved backup profiles\n"
            "  kairn runs [--json] [--demo]        List recent backup runs from journald\n"
            "  kairn --version | -v                Print version\n"
            "  kairn --help | -h                   Print this help\n\n"
            "GUI / Demo Options:\n"
            "  --demo                              Launch with realistic anonymized demo data\n"
            "  --demo-state=<state>                healthy | nas-offline | nas-missing | locked | running\n"
            "  --page=<0..4>                       Start on a specific navigation page\n"
            "  --subtab=<0..3>                     Start on a specific Policies & Storage sub-tab\n"
            "  --dialog=<name>                     Open dialog on launch: restore | estimate | profile | shortcuts\n")
                                 .arg(appVer);
        writeOut(help, capturedOutput);
        return 0;
    }

    const QString subcmd = findSubcommand(arguments);
    const bool jsonMode = arguments.contains(QStringLiteral("--json"));
    const bool demoMode = arguments.contains(QStringLiteral("--demo"));
    const QString demoState = extractFlagValue(arguments, QStringLiteral("--demo-state"));

    if (subcmd == QStringLiteral("profiles")) {
        QList<Profile> profiles;
        QString activeId;
        if (demoMode) {
            Backend b(nullptr, nullptr, true, demoState);
            profiles = b.profiles();
            activeId = b.activeProfileId();
        } else {
            ProfileStore store;
            profiles = store.loadProfiles();
            if (profiles.isEmpty())
                profiles = store.discoverProfiles();
            activeId = store.activeProfileId();
            if (activeId.isEmpty() && !profiles.isEmpty())
                activeId = profiles.first().id;
        }

        if (jsonMode) {
            QJsonArray arr;
            for (const auto &p : profiles) {
                QJsonObject o = p.toJson();
                o.insert(QStringLiteral("active"), p.id == activeId);
                arr.append(o);
            }
            const QJsonObject root{
                {"app", appName},
                {"version", appVer},
                {"activeProfileId", activeId},
                {"profiles", arr},
            };
            writeOut(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)), capturedOutput);
        } else {
            if (profiles.isEmpty()) {
                writeOut(QStringLiteral("No backup profiles found.\n"), capturedOutput);
            } else {
                for (const auto &p : profiles) {
                    const QString marker = (p.id == activeId) ? QStringLiteral("*") : QStringLiteral(" ");
                    writeOut(QStringLiteral("%1 %2 [%3]  %4\n")
                                 .arg(marker, p.name, profileModeToString(p.mode), p.configPath),
                             capturedOutput);
                }
            }
        }
        return 0;
    }

    if (subcmd == QStringLiteral("runs")) {
        QList<BackupRun> runs;
        if (demoMode) {
            Backend b(nullptr, nullptr, true, demoState);
            runs = b.backupRuns();
        } else {
            ProfileStore store;
            auto profiles = store.loadProfiles();
            if (profiles.isEmpty())
                profiles = store.discoverProfiles();
            QString svc = QStringLiteral("kopia-backup.service");
            if (!profiles.isEmpty() && !profiles.first().serviceName.isEmpty())
                svc = profiles.first().serviceName;
            SystemdClient systemd;
            runs = systemd.queryRuns(svc, 20);
        }

        if (jsonMode) {
            QJsonArray arr;
            for (const auto &r : runs)
                arr.append(r.toJson());
            const QJsonObject root{
                {"app", appName},
                {"version", appVer},
                {"count", runs.size()},
                {"runs", arr},
            };
            writeOut(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)), capturedOutput);
        } else {
            if (runs.isEmpty()) {
                writeOut(QStringLiteral("No recent backup runs recorded.\n"), capturedOutput);
            } else {
                for (const auto &r : runs) {
                    writeOut(QStringLiteral("%1  %-18s  %6s  %s\n")
                                 .arg(formatTimestamp(r.startTime))
                                 .replace(QStringLiteral("%-18s"), r.outcome.leftJustified(18))
                                 .replace(QStringLiteral("%6s"), formatDuration(r.durationSec).rightJustified(6))
                                 .replace(QStringLiteral("%s"), r.summary),
                             capturedOutput);
                }
            }
        }
        return 0;
    }

    // Default / `status` subcommand
    if (subcmd == QStringLiteral("status") || subcmd.isEmpty()) {
        if (demoMode) {
            Backend b(nullptr, nullptr, true, demoState);
            if (jsonMode) {
                const QJsonObject root{
                    {"app", appName},
                    {"version", appVer},
                    {"demo", true},
                    {"profile", b.activeProfile().toJson()},
                    {"heroState", b.heroState()},
                    {"headline", b.statusHeadline()},
                    {"unlocked", b.unlocked()},
                    {"schedulePaused", b.schedulePaused()},
                    {"nextRun", b.nextRunText()},
                    {"nasMountState", b.nasMountState()},
                    {"nasMountDetail", b.nasMountDetail()},
                };
                writeOut(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)), capturedOutput);
            } else {
                writeOut(QStringLiteral("Kairn %1 (demo)\nProfile: %2\nStatus:  %3\nNext:    %4\nNAS:     %5 (%6)\n")
                             .arg(appVer, b.activeProfileName(), b.statusHeadline(), b.nextRunText(),
                                  b.nasMountState(), b.nasMountDetail()),
                         capturedOutput);
            }
            return 0;
        }

        ProfileStore store;
        QList<Profile> profiles = store.loadProfiles();
        if (profiles.isEmpty())
            profiles = store.discoverProfiles();
        Profile active;
        const QString activeId = store.activeProfileId();
        for (const auto &p : profiles) {
            if (p.id == activeId) {
                active = p;
                break;
            }
        }
        if (active.id.isEmpty() && !profiles.isEmpty())
            active = profiles.first();

        const QString svc = active.serviceName.isEmpty() ? QStringLiteral("kopia-backup.service") : active.serviceName;
        const QString tmr = active.timerName.isEmpty() ? QStringLiteral("kopia-backup.timer") : active.timerName;
        const QString wrapperPath = active.wrapperScriptPath.isEmpty()
            ? QStringLiteral("/usr/local/bin/kopia-backup")
            : active.wrapperScriptPath;

        SystemdClient systemd;
        const SystemdStatus sysStatus = systemd.queryStatus(svc, tmr);
        const WrapperConfig wrapper = WrapperConfigEditor::parseFile(wrapperPath);
        const QList<BackupRun> recentRuns = systemd.queryRuns(svc, 5);

        MountHealth mountHealth;
        bool hasMountHealth = false;
        if (wrapper.valid && !wrapper.synologyHost.isEmpty()) {
            QStringList fullNasPaths;
            for (const QString &rel : wrapper.synologyPaths) {
                fullNasPaths.append(rel.startsWith(QLatin1Char('/'))
                                        ? rel
                                        : (wrapper.synologyMount + QLatin1Char('/') + rel));
            }
            MountMonitor monitor;
            QEventLoop loop;
            QTimer guardTimer;
            guardTimer.setSingleShot(true);
            QObject::connect(&monitor, &MountMonitor::mountChecked, &loop,
                             [&](const MountHealth &h) {
                                 mountHealth = h;
                                 hasMountHealth = true;
                                 loop.quit();
                             });
            QObject::connect(&guardTimer, &QTimer::timeout, &loop, &QEventLoop::quit);
            guardTimer.start(2500);
            monitor.checkMountAsync(wrapper.synologyHost, 2049, wrapper.synologyMount, wrapper.synologySource,
                                    fullNasPaths, 1500);
            if (!hasMountHealth)
                loop.exec();
        }

        if (jsonMode) {
            QJsonObject root{
                {"app", appName},
                {"version", appVer},
                {"ok", true},
                {"profile", active.toJson()},
                {"systemd", sysStatus.toJson()},
                {"wrapper", wrapper.toJson()},
                {"recentRunCount", recentRuns.size()},
            };
            if (hasMountHealth)
                root.insert(QStringLiteral("mount"), mountHealth.toJson());
            if (!recentRuns.isEmpty())
                root.insert(QStringLiteral("lastRun"), recentRuns.first().toJson());
            writeOut(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)), capturedOutput);
        } else {
            writeOut(QStringLiteral("Kairn %1\n").arg(appVer), capturedOutput);
            writeOut(QStringLiteral("Profile: %1 (%2)\n")
                         .arg(active.name.isEmpty() ? QStringLiteral("Unconfigured") : active.name,
                              profileModeToString(active.mode)),
                     capturedOutput);
            writeOut(QStringLiteral("Service: %1 (%2)\n")
                         .arg(svc, sysStatus.serviceResult.isEmpty() ? sysStatus.serviceActiveState : sysStatus.serviceResult),
                     capturedOutput);
            writeOut(QStringLiteral("Timer:   %1 (next: %2)\n")
                         .arg(tmr, sysStatus.nextRunTime.isValid() ? formatTimestamp(sysStatus.nextRunTime) : QStringLiteral("—")),
                     capturedOutput);
            writeOut(QStringLiteral("Sources: %1 local, %2 network\n")
                         .arg(wrapper.localPaths.size())
                         .arg(wrapper.synologyPaths.size()),
                     capturedOutput);
            if (hasMountHealth) {
                writeOut(QStringLiteral("Mount:   %1 (%2 — %3)\n")
                             .arg(mountStateToString(mountHealth.state), mountHealth.mountPoint, mountHealth.detail),
                         capturedOutput);
            }
        }
        return 0;
    }

    writeOut(QStringLiteral("Unknown command: %1\nRun `kairn --help` for usage.\n").arg(subcmd), capturedOutput);
    return 1;
}

} // namespace kairn
