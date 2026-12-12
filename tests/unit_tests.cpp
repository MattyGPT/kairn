#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include "core/rpc_protocol.h"
#include "core/types.h"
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
};

QTEST_MAIN(KairnUnitTests)
#include "unit_tests.moc"
