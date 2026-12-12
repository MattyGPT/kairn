#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QtTest>

#include "core/kopia_parser.h"
#include "core/mount_monitor.h"
#include "core/profile_store.h"
#include "core/restore_planner.h"
#include "core/rpc_protocol.h"
#include "core/systemd_client.h"
#include "core/types.h"
#include "core/wrapper_config.h"
#include "theme.h"
#include "translator.h"

namespace {

bool writeBytes(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int countLines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    writeBytes(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                            + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    QDirIterator it(folder, {"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo info(it.next());
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

} // namespace

class KairnUnitTests : public QObject {
    Q_OBJECT

private slots:
    void typesJsonRoundTrip() {
        kairn::Profile p;
        p.id = "sys-default";
        p.name = "System · IDrive e2";
        p.mode = kairn::ProfileMode::System;
        p.configPath = "/etc/kopia/repository.config";
        p.serviceName = "kopia-backup.service";
        p.timerName = "kopia-backup.timer";
        p.wrapperScriptPath = "/usr/local/bin/kopia-backup";
        p.managedSources = {"/home", "/etc"};
        p.autoDiscovered = true;

        const kairn::Profile p2 = kairn::Profile::fromJson(p.toJson());
        QCOMPARE(p2.id, p.id);
        QCOMPARE(p2.name, p.name);
        QCOMPARE(p2.mode, kairn::ProfileMode::System);
        QCOMPARE(p2.configPath, p.configPath);
        QCOMPARE(p2.managedSources, p.managedSources);
        QVERIFY(p2.autoDiscovered);

        kairn::MountHealth mh;
        mh.mountPoint = "/mnt/synology";
        mh.host = "192.168.10.20";
        mh.state = kairn::MountState::OfflineSafely;
        const kairn::MountHealth mh2 = kairn::MountHealth::fromJson(mh.toJson());
        QCOMPARE(mh2.state, kairn::MountState::OfflineSafely);
        QCOMPARE(mh2.mountPoint, mh.mountPoint);

        kairn::SnapshotInfo snap;
        snap.id = "abc123";
        snap.rootObjectId = "k0123456789abcdef";
        snap.sourcePath = "/home";
        snap.totalSizeBytes = 1024 * 1024;
        snap.pins = {"keep-forever"};
        snap.startTime = QDateTime::fromString("2026-12-12T03:15:00.000Z", Qt::ISODateWithMs);
        const kairn::SnapshotInfo snap2 = kairn::SnapshotInfo::fromJson(snap.toJson());
        QCOMPARE(snap2.id, snap.id);
        QCOMPARE(snap2.rootObjectId, snap.rootObjectId);
        QCOMPARE(snap2.totalSizeBytes, snap.totalSizeBytes);
        QCOMPARE(snap2.pins, snap.pins);
        QCOMPARE(snap2.startTime, snap.startTime);
    }

    void rpcProtocolRoundTripAndValidation() {
        kairn::RpcRequest req{42, kairn::rpc::methods::kRepoStatus, QJsonObject{{"config", "/tmp/repo.config"}}};
        kairn::RpcRequest parsedReq;
        QString err;
        QVERIFY(kairn::RpcRequest::parseLine(req.toLine(), &parsedReq, &err));
        QCOMPARE(parsedReq.id, 42);
        QCOMPARE(parsedReq.method, QString(kairn::rpc::methods::kRepoStatus));
        QCOMPARE(parsedReq.params.value("config").toString(), QString("/tmp/repo.config"));

        const kairn::RpcResponse okResp = kairn::RpcResponse::success(42, QJsonObject{{"connected", true}});
        kairn::RpcResponse parsedResp;
        QVERIFY(kairn::RpcResponse::parseLine(okResp.toLine(), &parsedResp, &err));
        QVERIFY(parsedResp.ok);
        QCOMPARE(parsedResp.id, 42);
        QVERIFY(parsedResp.result.toObject().value("connected").toBool());

        const kairn::RpcResponse errResp =
            kairn::RpcResponse::failure(42, kairn::rpc::kErrValidation, "bad param");
        QVERIFY(kairn::RpcResponse::parseLine(errResp.toLine(), &parsedResp, &err));
        QVERIFY(!parsedResp.ok);
        QCOMPARE(parsedResp.error.code, kairn::rpc::kErrValidation);

        const kairn::RpcNotification notif{kairn::rpc::notifications::kJobProgress, QJsonObject{{"percent", 50}}};
        kairn::RpcNotification parsedNotif;
        QVERIFY(kairn::RpcNotification::parseLine(notif.toLine(), &parsedNotif, &err));
        QCOMPARE(parsedNotif.method, QString(kairn::rpc::notifications::kJobProgress));

        QVERIFY(kairn::rpc::isAllowedMethod(kairn::rpc::methods::kSnapshotList));
        QVERIFY(!kairn::rpc::isAllowedMethod("shell.exec"));

        // Strict input validation rejects flag injection, traversal, and control chars.
        QVERIFY(kairn::validate::isValidObjectId("k0123456789abcdef"));
        QVERIFY(kairn::validate::isValidObjectId("k0123456789abcdef/subdir/file.txt"));
        QVERIFY(!kairn::validate::isValidObjectId("--delete-all"));
        QVERIFY(!kairn::validate::isValidObjectId("k0123/../etc/passwd"));
        QVERIFY(!kairn::validate::isValidObjectId("k0123\nfoo"));

        QVERIFY(kairn::validate::isValidAbsolutePath("/home/user/Family Camera Uploads 2"));
        QVERIFY(!kairn::validate::isValidAbsolutePath("relative/path"));
        QVERIFY(!kairn::validate::isValidAbsolutePath("/home/../etc"));
        QVERIFY(!kairn::validate::isValidAbsolutePath("/home/bad\npath"));

        QVERIFY(kairn::validate::isValidUnitName("kopia-backup.timer"));
        QVERIFY(!kairn::validate::isValidUnitName("--system"));
        QVERIFY(!kairn::validate::isValidUnitName("evil;rm -rf /"));

        QVERIFY(kairn::validate::isValidPolicyTarget("global"));
        QVERIFY(kairn::validate::isValidPolicyTarget("root@archbox:/home"));
        QVERIFY(!kairn::validate::isValidPolicyTarget("--global"));
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
        QCOMPARE(theme.textSize(), 12);
    }

    void themeReadsThePaletteAndTextSize() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(writeBytes(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                              "theme_type = \"dark\"\n"
                                                              "accent = \"#112233\"\n"
                                                              "bg = #fafafa # paper\n"
                                                              "foreground = '#202020'\n"
                                                              "color1 = \"#aa0000\"\n"));
        QVERIFY(writeBytes(dir.path() + "/shell.toml", "[font]\nbase-size = 14\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
        QCOMPARE(theme.textSize(), 14);
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(writeBytes(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(countLines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(writeBytes(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(countLines(hypr.filePath("calls")), 2);
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(countLines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(countLines(hypr.filePath("calls")), 3);
    }

    void translatorFallsBackToEnglishAndDetectsRtl() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(!translator.isRtl());
        QVERIFY(translator.translate("Main", "Save").isNull());

        QVERIFY(writeBytes(dir.path() + "/language", "ar\n"));
        QTRY_COMPARE(translator.language(), QString("ar"));
        QVERIFY(translator.isRtl());
    }

    void translatorFollowsLanguageAndPlurals() {
        QTemporaryDir dir;
        QVERIFY(writeBytes(dir.path() + "/language", "ru\n"));
        QVERIFY(writeBytes(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                        "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(writeBytes(dir.path() + "/ru.json",
                           R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void kopiaParserRepoStatusAndSnapshots() {
        // Real Kopia 0.23.1 `repository status --json` fixture.
        const QByteArray statusJson = R"({
            "configFile":"/etc/kopia/repository.config",
            "clientOptions":{
                "hostname":"workstation",
                "username":"root",
                "description":"Repository in S3: e2.idrivee2-42.com/my-backup-bucket",
                "readonly":false
            },
            "storage":{"type":"s3","config":{"bucket":"my-backup-bucket","endpoint":"e2.idrivee2-42.com"}},
            "contentFormat":{"hash":"BLAKE2B-256-128","encryption":"AES256-GCM-HMAC-SHA256","version":3},
            "objectFormat":{"splitter":"DYNAMIC-4M-BUZHASH"}
        })";

        QString err;
        const kairn::RepoStatus st = kairn::KopiaParser::parseRepoStatus(statusJson, &err);
        QVERIFY2(st.connected, qPrintable(err));
        QCOMPARE(st.configFile, QString("/etc/kopia/repository.config"));
        QCOMPARE(st.storageType, QString("s3"));
        QCOMPARE(st.hostname, QString("workstation"));
        QCOMPARE(st.username, QString("root"));
        QCOMPARE(st.hashAlgorithm, QString("BLAKE2B-256-128"));
        QCOMPARE(st.encryptionAlgorithm, QString("AES256-GCM-HMAC-SHA256"));
        QCOMPARE(st.splitter, QString("DYNAMIC-4M-BUZHASH"));
        QCOMPARE(st.formatVersion, QString("3"));
        QVERIFY(!st.readOnly);

        const kairn::RepoStatus badSt = kairn::KopiaParser::parseRepoStatus("{not valid json", &err);
        QVERIFY(!badSt.connected);
        QVERIFY(!err.isEmpty());

        // Real Kopia 0.23.1 `snapshot list -a --storage-stats --retention --json` fixture.
        const QByteArray snapJson = R"([
            {
                "id":"edcfb2c016d226e72d9e5b009a769e68",
                "source":{"host":"workstation","userName":"alex","path":"/home"},
                "description":"first snap",
                "startTime":"2026-12-11T03:15:00.123456789Z",
                "endTime":"2026-12-11T03:20:00.123456789Z",
                "stats":{"totalSize":613000,"fileCount":20,"cachedFiles":5,"nonCachedFiles":15,"dirCount":4,"errorCount":0},
                "rootEntry":{"name":"home","type":"d","obj":"k4f480833c855e30ae7e7dbbb457a6ee6","summ":{"size":613000,"files":20,"dirs":4}},
                "storageStats":{"newData":{"objectBytes":62800,"originalContentBytes":62800,"packedContentBytes":31400}},
                "retentionReason":["latest-2","daily-2"],
                "pins":["pre-upgrade"]
            },
            {
                "id":"0d3e314c046027d1edeb8de88b3d73e5",
                "source":{"host":"workstation","userName":"alex","path":"/home"},
                "description":"second snap",
                "startTime":"2026-12-12T03:15:00.963568939Z",
                "endTime":"2026-12-12T03:16:30.965074012Z",
                "stats":{"totalSize":2748000,"fileCount":25,"cachedFiles":20,"nonCachedFiles":5,"dirCount":5,"errorCount":1},
                "rootEntry":{"name":"home","type":"d","obj":"k0ae0af8952c537210dfd2c1c0aa744ac"},
                "tags":{"tag:env":"prod"},
                "incompleteReason":"interrupted",
                "storageStats":{"newData":{"objectBytes":2720,"originalContentBytes":2720,"packedContentBytes":1800}},
                "retentionReason":["latest-1","daily-1"]
            }
        ])";

        err.clear();
        const QList<kairn::SnapshotInfo> snaps = kairn::KopiaParser::parseSnapshotList(snapJson, &err);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QCOMPARE(snaps.size(), 2);

        QCOMPARE(snaps[0].id, QString("edcfb2c016d226e72d9e5b009a769e68"));
        QCOMPARE(snaps[0].rootObjectId, QString("k4f480833c855e30ae7e7dbbb457a6ee6"));
        QCOMPARE(snaps[0].sourceUser, QString("alex"));
        QCOMPARE(snaps[0].sourceHost, QString("workstation"));
        QCOMPARE(snaps[0].sourcePath, QString("/home"));
        QCOMPARE(snaps[0].durationSec, 300);
        QCOMPARE(snaps[0].totalSizeBytes, 613000);
        QCOMPARE(snaps[0].totalFileCount, 20);
        QCOMPARE(snaps[0].totalDirCount, 4);
        QCOMPARE(snaps[0].cachedFiles, 5);
        QCOMPARE(snaps[0].hashedFiles, 15);
        QCOMPARE(snaps[0].newDataBytes, 31400);
        QCOMPARE(snaps[0].pins, QStringList{"pre-upgrade"});
        QCOMPARE(snaps[0].retentionReasons, (QStringList{"latest-2", "daily-2"}));
        QVERIFY(!snaps[0].incomplete);
        QVERIFY(!snaps[0].isLatest);

        QCOMPARE(snaps[1].id, QString("0d3e314c046027d1edeb8de88b3d73e5"));
        QCOMPARE(snaps[1].durationSec, 90);
        QCOMPARE(snaps[1].errorCount, 1);
        QCOMPARE(snaps[1].newDataBytes, 1800);
        QCOMPARE(snaps[1].tags.value("tag:env").toString(), QString("prod"));
        QVERIFY(snaps[1].incomplete);
        QVERIFY(snaps[1].isLatest);
    }

    void kopiaParserShowDirAndLs() {
        const QByteArray showJson = R"({
            "stream":"kopia:directory",
            "entries":[
                {"name":"Family Camera Uploads 2","type":"d","mode":"0755","mtime":"2026-12-12T16:36:23.224720065Z","uid":1000,"gid":1000,"obj":"k2bd11cc43bc13e95a71c7b302c0f271a","summ":{"size":4096,"files":3,"dirs":1}},
                {"name":"café résumé.txt","type":"f","mode":"0644","size":1700,"mtime":"2026-12-12T16:36:23.808285906Z","uid":1000,"gid":1000,"obj":"1b3792e2f6c788557137710981d5b9c9"},
                {"name":"link.txt","type":"s","mode":"0777","size":15,"mtime":"2026-12-12T16:36:23.224740334Z","uid":1000,"gid":1000,"obj":"d570dcc3584d250393b9b3fef6e5621e"}
            ]
        })";

        QString err;
        const QList<kairn::DirEntry> dirEntries =
            kairn::KopiaParser::parseShowDirectory(showJson, "/mnt/synology", &err);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QCOMPARE(dirEntries.size(), 3);

        QCOMPARE(dirEntries[0].name, QString("Family Camera Uploads 2"));
        QCOMPARE(dirEntries[0].fullPath, QString("/mnt/synology/Family Camera Uploads 2"));
        QVERIFY(dirEntries[0].isDir());
        QCOMPARE(dirEntries[0].sizeBytes, 4096);
        QCOMPARE(dirEntries[0].objectId, QString("k2bd11cc43bc13e95a71c7b302c0f271a"));
        QVERIFY(dirEntries[0].modTime.isValid());

        QCOMPARE(dirEntries[1].name, QString("café résumé.txt"));
        QCOMPARE(dirEntries[1].type, QString("file"));
        QCOMPARE(dirEntries[1].sizeBytes, 1700);
        QCOMPARE(dirEntries[1].permissions, QString("0644"));

        QCOMPARE(dirEntries[2].name, QString("link.txt"));
        QVERIFY(dirEntries[2].isSymlink());

        // Fallback `kopia ls -l -o` text format.
        const QByteArray lsText =
            "drwxr-xr-x           13 2026-12-12 11:36:23 EST k2bd11cc43bc13e95a71c7b302c0f271a  Family Camera Uploads 2/\n"
            "-rw-r--r--         1700 2026-12-12 11:36:23 EST 1b3792e2f6c788557137710981d5b9c9   café résumé.txt\n"
            "Lrwxrwxrwx           15 2026-12-12 11:36:23 EST d570dcc3584d250393b9b3fef6e5621e   link.txt -> café résumé.txt\n";

        const QList<kairn::DirEntry> lsEntries = kairn::KopiaParser::parseLsOutput(lsText, "/home");
        QCOMPARE(lsEntries.size(), 3);
        QCOMPARE(lsEntries[0].name, QString("Family Camera Uploads 2"));
        QCOMPARE(lsEntries[0].fullPath, QString("/home/Family Camera Uploads 2"));
        QVERIFY(lsEntries[0].isDir());
        QCOMPARE(lsEntries[0].objectId, QString("k2bd11cc43bc13e95a71c7b302c0f271a"));
        QCOMPARE(lsEntries[1].name, QString("café résumé.txt"));
        QCOMPARE(lsEntries[1].sizeBytes, 1700);
        QVERIFY(lsEntries[2].isSymlink());
        QCOMPARE(lsEntries[2].name, QString("link.txt"));
        QCOMPARE(lsEntries[2].symlinkTarget, QString("café résumé.txt"));
    }

    void kopiaParserStatsPolicyMaintenanceEstimateDiff() {
        kairn::StorageStats stats;
        stats.logicalBytes = 200000;
        const QByteArray contentStatsRaw =
            "Count: 11\n"
            "Total Bytes: 100000\n"
            "Total Packed: 50000 (compression 50.0%)\n"
            "Average: 9090\n";
        const QByteArray blobStatsRaw =
            "Count: 14\n"
            "Total: 52000\n"
            "Average: 3714\n";

        QVERIFY(kairn::KopiaParser::parseContentStats(contentStatsRaw, &stats));
        QVERIFY(kairn::KopiaParser::parseBlobStats(blobStatsRaw, &stats));
        QCOMPARE(stats.contentCount, 11);
        QCOMPARE(stats.uniqueLogicalBytes, 100000);
        QCOMPARE(stats.packedBytes, 50000);
        QCOMPARE(stats.blobCount, 14);
        QCOMPARE(stats.storedBlobBytes, 52000);
        QCOMPARE(stats.dedupRatio, 2.0);
        QCOMPARE(stats.compressionRatio, 2.0);
        QCOMPARE(stats.savingsPercent, 74.0);

        // Policy effective + defined override distinction.
        const QByteArray effPolicyJson = R"({
            "retention":{"keepLatest":10,"keepHourly":48,"keepDaily":14,"keepWeekly":4,"keepMonthly":24,"keepAnnual":3},
            "files":{"ignore":["*.tmp"],"ignoreDotFiles":[".kopiaignore"],"ignoreCacheDirs":true},
            "compression":{"compressorName":"zstd"},
            "scheduling":{"intervalSeconds":3600,"timeOfDay":[{"hour":3,"min":15}]}
        })";
        const QByteArray defPolicyJson = R"({
            "retention":{"keepDaily":14},
            "files":{"ignore":["*.tmp"]},
            "compression":{"compressorName":"zstd"}
        })";

        QString err;
        const kairn::PolicyConfig pol =
            kairn::KopiaParser::parsePolicyShow(effPolicyJson, defPolicyJson, "root@workstation:/home", &err);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QVERIFY(!pol.isGlobal);
        QCOMPARE(pol.keepLatest, 10);
        QVERIFY(!pol.keepLatestOverridden);
        QCOMPARE(pol.keepDaily, 14);
        QVERIFY(pol.keepDailyOverridden);
        QCOMPARE(pol.ignoreRules, QStringList{"*.tmp"});
        QVERIFY(pol.ignoreRulesOverridden);
        QCOMPARE(pol.dotIgnoreFiles, QStringList{".kopiaignore"});
        QVERIFY(!pol.dotIgnoreFilesOverridden);
        QCOMPARE(pol.compressor, QString("zstd"));
        QVERIFY(pol.compressorOverridden);
        QCOMPARE(pol.intervalSeconds, 3600);
        QCOMPARE(pol.timesOfDay, QStringList{"03:15"});
        QVERIFY(!pol.timesOfDayOverridden);

        // Policy list JSON.
        const QByteArray policyListJson = R"([
            {"id":"g1","target":{"host":"","userName":"","path":""},"retention":{"keepDaily":7},"compression":{"compressorName":"none"}},
            {"id":"p1","target":{"host":"workstation","userName":"alex","path":"/home"},"retention":{"keepDaily":14},"files":{"ignore":["node_modules/"]}}
        ])";
        const QList<kairn::PolicyConfig> polList = kairn::KopiaParser::parsePolicyList(policyListJson, &err);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QCOMPARE(polList.size(), 2);
        QVERIFY(polList[0].isGlobal);
        QCOMPARE(polList[0].target, QString("global"));
        QVERIFY(!polList[1].isGlobal);
        QCOMPARE(polList[1].target, QString("alex@workstation:/home"));
        QVERIFY(polList[1].keepDailyOverridden);
        QVERIFY(!polList[1].keepLatestOverridden);
        QVERIFY(polList[1].ignoreRulesOverridden);

        // Maintenance info JSON (real Kopia 0.23.1 format).
        const QByteArray maintJson = R"({
            "owner":"root@workstation",
            "quick":{"enabled":true,"interval":3600000000000},
            "full":{"enabled":true,"interval":86400000000000},
            "schedule":{
                "nextFullMaintenance":"2026-12-13T11:36:23.803859818-05:00",
                "nextQuickMaintenance":"2026-12-12T12:36:23.803859958-05:00",
                "runs":{
                    "compact-single-epoch":[{"start":"2026-12-12T11:36:23.806532803-05:00","end":"2026-12-12T11:36:23.806550697-05:00","success":true}],
                    "full-rewrite-contents":[{"start":"2026-12-12T11:36:23.806249456-05:00","end":"2026-12-12T11:36:23.806393229-05:00","success":true}]
                }
            }
        })";
        const kairn::MaintenanceInfo mi = kairn::KopiaParser::parseMaintenanceInfo(maintJson, &err);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QCOMPARE(mi.owner, QString("root@workstation"));
        QVERIFY(mi.quickEnabled);
        QCOMPARE(mi.quickIntervalSec, 3600);
        QVERIFY(mi.fullEnabled);
        QCOMPARE(mi.fullIntervalSec, 86400);
        QVERIFY(mi.nextQuickRun.isValid());
        QVERIFY(mi.nextFullRun.isValid());
        QVERIFY(mi.lastQuickRun.isValid());
        QVERIFY(mi.lastFullRun.isValid());
        QCOMPARE(mi.lastQuickResult, QString("success"));
        QCOMPARE(mi.lastFullResult, QString("success"));

        // Estimate output with excluded files & dirs.
        const QByteArray estText =
            "Snapshot includes 3 file(s), total size 2.7 KB\n"
            "  1 KB  ... 10 KB:       2 files, total size 2.7 KB\n"
            "  0 B   ...  1 KB:       1 files, total size 13 B\n"
            "\n"
            "Snapshot excludes 2 file(s), total size 3 KB\n"
            " - skip.tmp - 3 KB\n"
            "Snapshot excludes 1 directories. Examples:\n"
            " - node_modules\n"
            "\n"
            "Estimated upload time: 12s at 10 Mbit/s\n";
        const kairn::EstimateResult est = kairn::KopiaParser::parseEstimateOutput(estText, "/home/src");
        QCOMPARE(est.sourcePath, QString("/home/src"));
        QCOMPARE(est.includedFiles, 3);
        QCOMPARE(est.includedBytes, 2700);
        QCOMPARE(est.excludedFiles, 2);
        QCOMPARE(est.excludedBytes, 3000);
        QCOMPARE(est.excludedDirs, 1);
        QCOMPARE(est.estimatedUploadTime, QString("12s at 10 Mbit/s"));
        QCOMPARE(est.sampleExcluded, (QStringList{"skip.tmp", "node_modules"}));

        // Diff --stats-only JSON & normal diff text.
        const QByteArray diffText =
            "added file ./added.txt (1700 bytes)\n"
            "changed ./hello world.txt at 2026-12-12 11:36:23 -0500 EST (size 600 -> 1020)\n"
            "{\"fileEntries\":{\"added\":1,\"removed\":2,\"modified\":3},\"directoryEntries\":{\"added\":4,\"removed\":5}}\n";
        const kairn::DiffResult diff = kairn::KopiaParser::parseDiffOutput(diffText, "k1", "k2");
        QCOMPARE(diff.filesAdded, 1);
        QCOMPARE(diff.filesRemoved, 2);
        QCOMPARE(diff.filesModified, 3);
        QCOMPARE(diff.dirsAdded, 4);
        QCOMPARE(diff.dirsRemoved, 5);
        QCOMPARE(diff.lines.size(), 2);

        // Progress line parser.
        kairn::JobProgress prog;
        QVERIFY(kairn::KopiaParser::parseBackupProgressLine("Snapshotting root@workstation:/home ...", &prog));
        QCOMPARE(prog.currentPath, QString("/home"));
        QVERIFY(kairn::KopiaParser::parseBackupProgressLine(
            " * 0 hashing, 10 hashed (50 MB), 40 cached (200 MB), uploaded 12 MB, estimated 500 MB (50.0%) 1m left",
            &prog));
        QCOMPARE(prog.filesProcessed, 50);
        QCOMPARE(prog.bytesProcessed, 250000000);
        QCOMPARE(prog.totalBytes, 500000000);
        QCOMPARE(prog.percent, 50.0);
    }

    void wrapperConfigRealScriptRoundTripAndSafety() {
        // Realistic /usr/local/bin/kopia-backup wrapper fixture (strictly in temp dir!).
        const QString realScript = QStringLiteral(R"BASH(#!/usr/bin/env bash
set -euo pipefail

CONFIG="/etc/kopia/repository.config"
SYNOLOGY_HOST="192.168.10.20"
SYNOLOGY_MOUNT="/mnt/synology"
SYNOLOGY_SOURCE="${SYNOLOGY_HOST}:/volume1/homes"

LOCAL_PATHS=(
  "/home"
  "/etc"
  "/boot"
  "/root"
  "/var/lib"
)

SYNOLOGY_PATHS=(
  "/mnt/synology/Family-Archive-recovery"
  "/mnt/synology/alex/Drive/Workstation/Projects"
  "/mnt/synology/alex/Drive/Media/Photos"
  "/mnt/synology/alex/Drive/Photos/Family Camera Uploads 2"
)

PATHS=("${LOCAL_PATHS[@]}")
MISSING=0

# Check NFS port before touching /mnt/synology so automount doesn't stall off-LAN
if timeout 2 bash -c "exec 3<>/dev/tcp/${SYNOLOGY_HOST}/2049" 2>/dev/null; then
  if timeout 10 ls "${SYNOLOGY_MOUNT}" >/dev/null 2>&1 \
     && [[ "$(findmnt -n -o SOURCE -t nfs,nfs4 "${SYNOLOGY_MOUNT}" 2>/dev/null || true)" == "${SYNOLOGY_SOURCE}" ]]; then
    for p in "${SYNOLOGY_PATHS[@]}"; do
      if [[ -d "$p" ]]; then
        PATHS+=("$p")
      else
        echo "ERROR: Expected Synology backup path is missing: $p" >&2
        MISSING=1
      fi
    done
  else
    echo "WARN: ${SYNOLOGY_HOST} responded on port 2049, but ${SYNOLOGY_MOUNT} did not mount ${SYNOLOGY_SOURCE}; skipping NAS paths." >&2
  fi
else
  echo "INFO: Synology (${SYNOLOGY_HOST}) unreachable; backing up local paths only." >&2
fi

/usr/bin/kopia snapshot create --config-file="${CONFIG}" "${PATHS[@]}"
exit "${MISSING}"
)BASH");

        const kairn::WrapperConfig parsed =
            kairn::WrapperConfigEditor::parseContent(realScript, "/tmp/fake-kopia-backup");
        QVERIFY(parsed.valid);
        QVERIFY(parsed.editable);
        QCOMPARE(parsed.configPath, QString("/etc/kopia/repository.config"));
        QCOMPARE(parsed.synologyHost, QString("192.168.10.20"));
        QCOMPARE(parsed.synologyMount, QString("/mnt/synology"));
        QCOMPARE(parsed.synologySource, QString("192.168.10.20:/volume1/homes"));
        QCOMPARE(parsed.localPaths, (QStringList{"/home", "/etc", "/boot", "/root", "/var/lib"}));
        QCOMPARE(parsed.synologyPaths.size(), 4);
        QCOMPARE(parsed.synologyPaths.last(), QString("/mnt/synology/alex/Drive/Photos/Family Camera Uploads 2"));

        // Exact byte-for-byte identity round-trip!
        QString err;
        const QString sameRendered =
            kairn::WrapperConfigEditor::rewriteArrays(realScript, parsed.localPaths, parsed.synologyPaths, &err);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QCOMPARE(sameRendered, realScript);

        // Update arrays including a new path with spaces; non-array lines must be byte-for-byte preserved.
        QStringList newLocal = parsed.localPaths;
        newLocal << "/opt/my data";
        QStringList newSyn = parsed.synologyPaths;
        newSyn << "/mnt/synology/Family Photos 2026";
        const QString updated =
            kairn::WrapperConfigEditor::rewriteArrays(realScript, newLocal, newSyn, &err);
        QVERIFY2(!updated.isEmpty(), qPrintable(err));
        QVERIFY(kairn::WrapperConfigEditor::validateShellSyntax(updated, &err));
        QVERIFY(updated.contains("\"/mnt/synology/alex/Drive/Photos/Family Camera Uploads 2\""));
        QVERIFY(updated.contains("\"/opt/my data\""));
        QVERIFY(updated.contains("\"/mnt/synology/Family Photos 2026\""));
        // Verify footer / logic outside arrays is untouched byte-for-byte.
        const qsizetype tailPos = realScript.indexOf("PATHS=(\"${LOCAL_PATHS[@]}\")");
        QVERIFY(tailPos > 0);
        QCOMPARE(updated.mid(updated.indexOf("PATHS=(\"${LOCAL_PATHS[@]}\")")), realScript.mid(tailPos));

        const QString diff = kairn::WrapperConfigEditor::diffPreview(realScript, updated);
        QVERIFY(diff.contains("+\"") || diff.contains("+  \"/opt/my data\""));

        // Injection, control chars, newlines, and traversal MUST be rejected.
        QVERIFY(kairn::WrapperConfigEditor::rewriteArrays(realScript, {"/home/$(whoami)"}, newSyn, &err).isEmpty());
        QVERIFY(kairn::WrapperConfigEditor::rewriteArrays(realScript, {"/home/`id`"}, newSyn, &err).isEmpty());
        QVERIFY(kairn::WrapperConfigEditor::rewriteArrays(realScript, {"/home;rm -rf /"}, newSyn, &err).isEmpty());
        QVERIFY(kairn::WrapperConfigEditor::rewriteArrays(realScript, {"/home\n/evil"}, newSyn, &err).isEmpty());
        QVERIFY(kairn::WrapperConfigEditor::rewriteArrays(realScript, {"/home/../etc"}, newSyn, &err).isEmpty());
        QVERIFY(kairn::WrapperConfigEditor::rewriteArrays(realScript, {"relative/path"}, newSyn, &err).isEmpty());

        // Unrecognized custom script MUST be read-only (`editable == false`).
        const QString customScript = "#!/usr/bin/env bash\nkopia snapshot create /home\n";
        const kairn::WrapperConfig customCfg = kairn::WrapperConfigEditor::parseContent(customScript);
        QVERIFY(!customCfg.editable);
        QVERIFY(kairn::WrapperConfigEditor::rewriteArrays(customScript, {"/home"}, {}, &err).isEmpty());

        // Atomic write + .bak creation + 0755 permission preservation in temp dir.
        QTemporaryDir dir;
        const QString scriptPath = dir.filePath("kopia-backup");
        const QString backupDir = dir.filePath("backups");
        QVERIFY(writeBytes(scriptPath, realScript.toUtf8()));
        const QFileDevice::Permissions execPerms =
            QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner | QFileDevice::ReadGroup
            | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::ExeOther;
        QVERIFY(QFile::setPermissions(scriptPath, execPerms));

        err.clear();
        QVERIFY2(kairn::WrapperConfigEditor::applyAtomically(scriptPath, newLocal, newSyn, backupDir, &err),
                 qPrintable(err));

        // Verify 0755 permissions preserved, updated content on disk, and .bak contains exact original.
        const QFileDevice::Permissions actualPerms = QFileInfo(scriptPath).permissions();
        QCOMPARE(actualPerms & execPerms, execPerms);
        QVERIFY(!actualPerms.testFlag(QFileDevice::WriteGroup));
        QVERIFY(!actualPerms.testFlag(QFileDevice::WriteOther));
        const kairn::WrapperConfig reparsed = kairn::WrapperConfigEditor::parseFile(scriptPath);
        QVERIFY(reparsed.editable);
        QCOMPARE(reparsed.localPaths, newLocal);
        QCOMPARE(reparsed.synologyPaths, newSyn);

        const QStringList baks = QDir(backupDir).entryList({"*.bak"}, QDir::Files);
        QCOMPARE(baks.size(), 1);
        QFile bakFile(backupDir + "/" + baks.first());
        QVERIFY(bakFile.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(bakFile.readAll()), realScript);

        // Failed apply (injection) leaves scriptPath untouched.
        QVERIFY(!kairn::WrapperConfigEditor::applyAtomically(scriptPath, {"/home/$(id)"}, newSyn, backupDir, &err));
        const kairn::WrapperConfig afterFail = kairn::WrapperConfigEditor::parseFile(scriptPath);
        QCOMPARE(afterFail.localPaths, newLocal);
    }

    void systemdClientJournalRunsDiagnosticsAndDropIn() {
        // Multi-invocation journalctl -o json fixture covering:
        //  1) Successful NAS-offline run (both _SYSTEMD_INVOCATION_ID and PID1 INVOCATION_ID)
        //  2) Failed run with missing NAS subpath
        //  3) Byte-array encoded MESSAGE
        const QByteArray jsonl =
            "{\"INVOCATION_ID\":\"inv-ok\",\"__REALTIME_TIMESTAMP\":\"1797079460000000\",\"PRIORITY\":\"6\",\"MESSAGE\":\"Starting Kopia Encrypted Backup...\"}\n"
            "{\"_SYSTEMD_INVOCATION_ID\":\"inv-ok\",\"__REALTIME_TIMESTAMP\":\"1797079461000000\",\"PRIORITY\":\"6\",\"MESSAGE\":\"INFO: Synology (192.168.10.20) unreachable; backing up local paths only.\"}\n"
            "{\"_SYSTEMD_INVOCATION_ID\":\"inv-ok\",\"__REALTIME_TIMESTAMP\":\"1797079467000000\",\"PRIORITY\":\"6\",\"MESSAGE\":\"Snapshotting root@workstation:/home ...\"}\n"
            "{\"_SYSTEMD_INVOCATION_ID\":\"inv-ok\",\"__REALTIME_TIMESTAMP\":\"1797079520000000\",\"PRIORITY\":\"6\",\"MESSAGE\":[70,105,110,105,115,104,101,100,32,102,117,108,108,32,109,97,105,110,116,101,110,97,110,99,101,46]}\n"
            "{\"INVOCATION_ID\":\"inv-ok\",\"__REALTIME_TIMESTAMP\":\"1797079580000000\",\"PRIORITY\":\"6\",\"JOB_RESULT\":\"done\",\"MESSAGE\":\"kopia-backup.service: Deactivated successfully.\"}\n"
            "{\"INVOCATION_ID\":\"inv-fail\",\"__REALTIME_TIMESTAMP\":\"1797165860000000\",\"PRIORITY\":\"6\",\"MESSAGE\":\"Starting Kopia Encrypted Backup...\"}\n"
            "{\"_SYSTEMD_INVOCATION_ID\":\"inv-fail\",\"__REALTIME_TIMESTAMP\":\"1797165865000000\",\"PRIORITY\":\"3\",\"MESSAGE\":\"ERROR: Expected Synology backup path is missing: /mnt/synology/alex/Drive/Photos/Family Camera Uploads 2\"}\n"
            "{\"INVOCATION_ID\":\"inv-fail\",\"__REALTIME_TIMESTAMP\":\"1797165900000000\",\"PRIORITY\":\"3\",\"JOB_RESULT\":\"failed\",\"MESSAGE\":\"kopia-backup.service: Failed with result 'exit-code'.\"}\n";

        const QList<kairn::BackupRun> runs = kairn::SystemdClient::parseJournalJsonLines(jsonl);
        QCOMPARE(runs.size(), 2);
        // Sorted newest-first: inv-fail then inv-ok.
        QCOMPARE(runs[0].id, QString("inv-fail"));
        QCOMPARE(runs[0].outcome, QString("failed"));
        QCOMPARE(runs[0].durationSec, 40);
        QVERIFY(runs[0].errorCount >= 1);

        QCOMPARE(runs[1].id, QString("inv-ok"));
        QCOMPARE(runs[1].outcome, QString("success_nas_offline"));
        QCOMPARE(runs[1].durationSec, 120);
        QVERIFY(runs[1].logText.contains("Finished full maintenance."));
        QVERIFY(runs[1].summary.contains("/home"));

        // Failure diagnostics classifier across all categories.
        const auto dMissing = kairn::SystemdClient::classifyFailure(
            "ERROR: Expected Synology backup path is missing: /mnt/synology/alex/Drive/Photos/Family Camera Uploads 2");
        QCOMPARE(dMissing.category, kairn::DiagnosticCategory::MissingNasSubpath);
        QCOMPARE(dMissing.offendingPath, QString("/mnt/synology/alex/Drive/Photos/Family Camera Uploads 2"));

        QCOMPARE(kairn::SystemdClient::classifyFailure("dial tcp 10.0.0.1:443: i/o timeout").category,
                 kairn::DiagnosticCategory::NetworkUnreachable);
        QCOMPARE(kairn::SystemdClient::classifyFailure("ERROR repository is locked by another process").category,
                 kairn::DiagnosticCategory::RepoLocked);
        QCOMPARE(kairn::SystemdClient::classifyFailure("open /root/secret: permission denied").category,
                 kairn::DiagnosticCategory::PermissionDenied);
        QCOMPARE(kairn::SystemdClient::classifyFailure("write /var/cache/kopia: no space left on device").category,
                 kairn::DiagnosticCategory::DiskFull);
        QCOMPARE(kairn::SystemdClient::classifyFailure("ERROR failed to open repository: invalid password").category,
                 kairn::DiagnosticCategory::ConfigInvalid);
        QCOMPARE(kairn::SystemdClient::classifyFailure("some totally unrecognized failure xyz").category,
                 kairn::DiagnosticCategory::Unknown);
        QCOMPARE(kairn::SystemdClient::classifyFailure("").category, kairn::DiagnosticCategory::None);

        // Calendar validation + atomic drop-in writing into temp override dir.
        QStringList nextRuns;
        QString err;
        QVERIFY2(kairn::SystemdClient::validateCalendarExpression("*-*-* 03:15:00", &nextRuns, &err), qPrintable(err));
        QVERIFY(nextRuns.size() >= 3);
        QVERIFY(!kairn::SystemdClient::validateCalendarExpression("not-a-valid-calendar!!", nullptr, &err));

        const QString dropInText = kairn::SystemdClient::generateTimerDropIn("*-*-* 04:00:00", "15m", true);
        QVERIFY(dropInText.contains("OnCalendar=\nOnCalendar=*-*-* 04:00:00\n"));
        QVERIFY(dropInText.contains("RandomizedDelaySec=15m\n"));
        QVERIFY(dropInText.contains("Persistent=true\n"));

        QTemporaryDir dropInDir;
        QVERIFY2(kairn::SystemdClient::applyTimerDropInAtomically("kopia-backup.timer", "*-*-* 04:00:00", "15m", true,
                                                                  dropInDir.path(), &err),
                 qPrintable(err));
        QFile written(dropInDir.filePath("kairn-override.conf"));
        QVERIFY(written.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(written.readAll()), dropInText);

        // Invalid calendar rejected without modifying existing kairn-override.conf.
        QVERIFY(!kairn::SystemdClient::applyTimerDropInAtomically("kopia-backup.timer", "invalid-cal!!", "15m", true,
                                                                  dropInDir.path(), &err));
        QFile stillGood(dropInDir.filePath("kairn-override.conf"));
        QVERIFY(stillGood.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(stillGood.readAll()), dropInText);
    }

    void mountMonitorThreeStateHealthAndAsyncProbe() {
        QTemporaryDir nasSim;
        const QString sub1 = nasSim.filePath("Projects");
        const QString sub2 = nasSim.filePath("Family Camera Uploads 2");
        const QString missingSub = nasSim.filePath("Missing Folder");
        QVERIFY(QDir().mkpath(sub1));
        QVERIFY(QDir().mkpath(sub2));

        // Realistic nested findmnt -J output with autofs + nfs4 child at the mountpoint.
        const QByteArray mountedJson = QStringLiteral(R"({
            "filesystems":[
                {
                    "target":"/",
                    "source":"/dev/mapper/root",
                    "fstype":"btrfs",
                    "children":[
                        {
                            "target":"%1",
                            "source":"systemd-1",
                            "fstype":"autofs",
                            "children":[
                                {
                                    "target":"%1",
                                    "source":"192.168.10.20:/volume1/homes",
                                    "fstype":"nfs4"
                                }
                            ]
                        }
                    ]
                }
            ]
        })").arg(nasSim.path()).toUtf8();

        // 1. Off-LAN (hostReachable=false) -> OfflineSafely (even if missingSub is listed, never red!).
        const kairn::MountHealth offline = kairn::MountMonitor::evaluateMount(
            false, mountedJson, nasSim.path(), "192.168.10.20:/volume1/homes", {sub1, missingSub});
        QCOMPARE(offline.state, kairn::MountState::OfflineSafely);
        QVERIFY(!offline.hostReachable);
        QVERIFY(!offline.mounted);
        QVERIFY(offline.missingPaths.isEmpty());

        // 2. Host reachable + mounted + all subpaths exist -> Mounted (green).
        const kairn::MountHealth mounted = kairn::MountMonitor::evaluateMount(
            true, mountedJson, nasSim.path(), "192.168.10.20:/volume1/homes", {sub1, sub2});
        QCOMPARE(mounted.state, kairn::MountState::Mounted);
        QVERIFY(mounted.hostReachable);
        QVERIFY(mounted.mounted);
        QCOMPARE(mounted.fsType, QString("nfs4"));
        QVERIFY(mounted.missingPaths.isEmpty());

        // 3. Host reachable + mounted + missing subpath -> PathMissing (red) with exact missingPaths.
        const kairn::MountHealth missing = kairn::MountMonitor::evaluateMount(
            true, mountedJson, nasSim.path(), "192.168.10.20:/volume1/homes", {sub1, missingSub});
        QCOMPARE(missing.state, kairn::MountState::PathMissing);
        QVERIFY(missing.mounted);
        QCOMPARE(missing.missingPaths, QStringList{missingSub});

        // 4. Autofs-only (unmounted) -> OfflineSafely.
        const QByteArray autofsOnly = QStringLiteral(R"({
            "filesystems":[{"target":"%1","source":"systemd-1","fstype":"autofs"}]
        })").arg(nasSim.path()).toUtf8();
        const kairn::MountHealth unmounted = kairn::MountMonitor::evaluateMount(
            true, autofsOnly, nasSim.path(), "192.168.10.20:/volume1/homes", {sub1});
        QCOMPARE(unmounted.state, kairn::MountState::OfflineSafely);
        QVERIFY(!unmounted.mounted);

        QVERIFY(kairn::MountMonitor::isNetworkOrRemovableFs("nfs4"));
        QVERIFY(kairn::MountMonitor::isNetworkOrRemovableFs("cifs"));
        QVERIFY(!kairn::MountMonitor::isNetworkOrRemovableFs("btrfs"));
        QVERIFY(!kairn::MountMonitor::findMountPointForPath(nasSim.path()).isEmpty());

        // 5. Async non-blocking probe against a closed localhost port finishes swiftly with OfflineSafely.
        QTcpServer ephemeral;
        QVERIFY(ephemeral.listen(QHostAddress::LocalHost, 0));
        const int closedPort = ephemeral.serverPort();
        ephemeral.close();

        kairn::MountMonitor monitor;
        QSignalSpy spy(&monitor, &kairn::MountMonitor::mountChecked);
        monitor.checkMountAsync("127.0.0.1", closedPort, nasSim.path(), "192.168.10.20:/volume1/homes", {sub1}, 1000);
        QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 2500);
        const auto asyncHealth = spy.takeFirst().at(0).value<kairn::MountHealth>();
        QCOMPARE(asyncHealth.state, kairn::MountState::OfflineSafely);
        QVERIFY(!asyncHealth.hostReachable);
    }

    void restorePlannerSafetyDiskGuardAndRedactor() {
        QTemporaryDir baseDir;
        const QDateTime fixedNow(QDate(2026, 12, 12), QTime(14, 30, 0));

        // Default non-colliding destination generation.
        const QString dest1 =
            kairn::RestorePlanner::defaultRestoreDestination("/mnt/synology/Family Camera Uploads 2", fixedNow, baseDir.path());
        QCOMPARE(dest1, baseDir.filePath("Family-Camera-Uploads-2-2026-12-12_1430"));
        QVERIFY(QDir().mkpath(dest1));
        const QString dest2 =
            kairn::RestorePlanner::defaultRestoreDestination("/mnt/synology/Family Camera Uploads 2", fixedNow, baseDir.path());
        QCOMPARE(dest2, baseDir.filePath("Family-Camera-Uploads-2-2026-12-12_1430-2"));

        // Default safe restore plan: non-overwrite + skip-existing + skip-owners.
        kairn::RestoreOptions opts;
        opts.objectId = "k0123456789abcdef";
        opts.sourcePath = "/home/alex/Documents";
        opts.destinationPath = baseDir.filePath("safe-out");
        opts.estimatedBytes = 10000;

        const kairn::RestorePlan safePlan = kairn::RestorePlanner::buildPlan(opts, 100000, false);
        QVERIFY(safePlan.allowed);
        QVERIFY(safePlan.kopiaArgs.contains("--no-overwrite-files"));
        QVERIFY(safePlan.kopiaArgs.contains("--no-overwrite-directories"));
        QVERIFY(safePlan.kopiaArgs.contains("--no-overwrite-symlinks"));
        QVERIFY(safePlan.kopiaArgs.contains("--skip-existing"));
        QVERIFY(safePlan.kopiaArgs.contains("--skip-owners"));
        QCOMPARE(safePlan.kopiaArgs.last(), opts.destinationPath);

        // Overwrite without explicit confirmation is BLOCKED.
        opts.overwriteExisting = true;
        opts.overwriteConfirmed = false;
        const kairn::RestorePlan blockedOverwrite = kairn::RestorePlanner::buildPlan(opts, 100000, false);
        QVERIFY(!blockedOverwrite.allowed);
        QVERIFY(!blockedOverwrite.blockingErrors.isEmpty());
        QVERIFY(blockedOverwrite.kopiaArgs.isEmpty());

        // Overwrite WITH explicit confirmation forces `--write-files-atomically` even if writeAtomically=false!
        opts.overwriteConfirmed = true;
        opts.writeAtomically = false;
        opts.ignorePermissionErrors = true;
        const kairn::RestorePlan confirmedOverwrite = kairn::RestorePlanner::buildPlan(opts, 100000, false);
        QVERIFY(confirmedOverwrite.allowed);
        QVERIFY(confirmedOverwrite.kopiaArgs.contains("--write-files-atomically"));
        QVERIFY(confirmedOverwrite.kopiaArgs.contains("--overwrite-files"));
        QVERIFY(confirmedOverwrite.kopiaArgs.contains("--ignore-permission-errors"));
        QVERIFY(!confirmedOverwrite.kopiaArgs.contains("--skip-existing"));

        // Disk space guard blocks when available < required + safety margin.
        opts.estimatedBytes = 50000;
        const kairn::RestorePlan lowSpace = kairn::RestorePlanner::buildPlan(opts, 51000, false);
        QVERIFY(!lowSpace.allowed);
        QCOMPARE(lowSpace.requiredBytes, 55000);
        QVERIFY(!lowSpace.blockingErrors.isEmpty());

        // Injection & path traversal blocked.
        kairn::RestoreOptions badObj = opts;
        badObj.objectId = "--delete-extra";
        QVERIFY(!kairn::RestorePlanner::buildPlan(badObj, 1000000, false).allowed);

        kairn::RestoreOptions badSub = opts;
        badSub.subpath = "../../etc/shadow";
        QVERIFY(!kairn::RestorePlanner::buildPlan(badSub, 1000000, false).allowed);

        kairn::RestoreOptions badDest = opts;
        badDest.destinationPath = "/tmp/../etc";
        QVERIFY(!kairn::RestorePlanner::buildPlan(badDest, 1000000, false).allowed);

        // Secret redactor scrubs passwords, S3/IDrive keys, bearer tokens, JSON secrets, and URL credentials.
        const QString sensitive =
            "KOPIA_PASSWORD=SuperSecret123! AWS_SECRET_ACCESS_KEY=wJalrXUtnFEMI/K7MDENG/bPxRfiCYEXAMPLEKEY\n"
            "kopia repository connect s3 --password mypass --token=tok_abc999\n"
            "Authorization: Bearer eyJhbGciOiJIUzI1NiJ9.secretpayload.sig\n"
            "{\"secretAccessKey\":\"idrive-secret-val\",\"repoPassword\":\"repo-pw\"}\n"
            "Key AKIAIOSFODNN7EXAMPLE https://user:urlpass@e2.idrivee2-42.com/bucket\n"
            "Normal log line: Snapshotting /home completed in 4s\n";

        const QString redacted = kairn::RestorePlanner::redactSecrets(sensitive);
        QVERIFY(!redacted.contains("SuperSecret123!"));
        QVERIFY(!redacted.contains("wJalrXUtnFEMI"));
        QVERIFY(!redacted.contains("mypass"));
        QVERIFY(!redacted.contains("tok_abc999"));
        QVERIFY(!redacted.contains("eyJhbGciOiJIUzI1NiJ9"));
        QVERIFY(!redacted.contains("idrive-secret-val"));
        QVERIFY(!redacted.contains("repo-pw"));
        QVERIFY(!redacted.contains("AKIAIOSFODNN7EXAMPLE"));
        QVERIFY(!redacted.contains("urlpass"));
        QVERIFY(redacted.contains("[REDACTED]"));
        QVERIFY(redacted.contains("Normal log line: Snapshotting /home completed in 4s"));
    }

    void profileStoreDiscoveryAndAtomicPersistence() {
        QTemporaryDir dir;
        const QString userCfg = dir.filePath("user-repo.config");
        const QString wrapperPath = dir.filePath("kopia-backup");
        const QString unreachableSysCfg = dir.filePath("root-only/repository.config"); // intentionally non-existent to simulate unreadable /etc/kopia

        QVERIFY(writeBytes(userCfg, "{}"));
        QVERIFY(writeBytes(wrapperPath,
                           QStringLiteral("#!/usr/bin/env bash\n"
                                          "CONFIG=\"%1\"\n"
                                          "LOCAL_PATHS=(\n  \"/home\"\n  \"/etc\"\n)\n"
                                          "SYNOLOGY_PATHS=(\n  \"/mnt/synology/Family Camera Uploads 2\"\n)\n"
                                          "/usr/bin/kopia snapshot create --config-file=\"${CONFIG}\" \"${LOCAL_PATHS[@]}\"\n")
                               .arg(unreachableSysCfg)
                               .toUtf8()));

        kairn::ProfileStore store(dir.filePath("kairn/profiles.json"));
        const QList<kairn::Profile> discovered = store.discoverProfiles(unreachableSysCfg, userCfg, wrapperPath);
        QCOMPARE(discovered.size(), 2);

        QCOMPARE(discovered[0].mode, kairn::ProfileMode::System);
        QCOMPARE(discovered[0].configPath, unreachableSysCfg);
        QCOMPARE(discovered[0].wrapperScriptPath, wrapperPath);
        QVERIFY(!discovered[0].readOnlyWrapper);
        QCOMPARE(discovered[0].managedSources,
                 (QStringList{"/home", "/etc", "/mnt/synology/Family Camera Uploads 2"}));

        QCOMPARE(discovered[1].mode, kairn::ProfileMode::User);
        QCOMPARE(discovered[1].configPath, userCfg);

        // Atomic save/load + activeProfileId preservation.
        QString err;
        QVERIFY2(store.saveProfiles(discovered, &err), qPrintable(err));
        QVERIFY2(store.setActiveProfileId(discovered[0].id, &err), qPrintable(err));
        QCOMPARE(store.activeProfileId(), discovered[0].id);

        QList<kairn::Profile> loaded = store.loadProfiles(&err);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QCOMPARE(loaded.size(), 2);
        QCOMPARE(loaded[0].managedSources, discovered[0].managedSources);

        // Saving updated profile list preserves activeProfileId.
        kairn::Profile custom;
        custom.id = "custom-nas";
        custom.name = "Local NAS Repo";
        custom.mode = kairn::ProfileMode::User;
        custom.configPath = dir.filePath("custom.config");
        loaded.append(custom);
        QVERIFY2(store.saveProfiles(loaded, &err), qPrintable(err));
        QCOMPARE(store.activeProfileId(), discovered[0].id);
        QCOMPARE(store.loadProfiles(&err).size(), 3);
    }
};

QTEST_MAIN(KairnUnitTests)
#include "unit_tests.moc"
