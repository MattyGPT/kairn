#include <QBuffer>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QPainter>
#include <QProcess>
#include <QSignalSpy>
#include <QTimer>
#include <QtTest>
#include <cerrno>
#include <csignal>

#include "broker_client.h"
#include "core/rpc_protocol.h"
#include "core/types.h"
#include "hermetic_repo.h"

namespace {

kairn::RpcResponse callSync(kairn::IBrokerClient &broker, const QString &method, const QJsonObject &params = {},
                            int timeoutMs = 60000) {
    kairn::RpcResponse result;
    bool done = false;
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);

    broker.call(method, params, [&result, &done, &loop](const kairn::RpcResponse &resp) {
        result = resp;
        done = true;
        if (loop.isRunning())
            loop.quit();
    });

    if (!done) {
        timer.start(timeoutMs);
        loop.exec();
    }
    if (!done) {
        return kairn::RpcResponse::failure(0, kairn::rpc::kErrInternal,
                                           QStringLiteral("Timed out waiting for RPC: ") + method);
    }
    return result;
}

bool waitForConnected(kairn::IBrokerClient &broker, int timeoutMs = 10000) {
    if (broker.isConnected())
        return true;
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(&broker, &kairn::IBrokerClient::connectedChanged, &loop, [&loop](bool connected) {
        if (connected)
            loop.quit();
    });
    QObject::connect(&broker, &kairn::IBrokerClient::brokerError, &loop, &QEventLoop::quit);
    timer.start(timeoutMs);
    loop.exec();
    return broker.isConnected();
}

} // namespace

class KairnIntegrationTests : public QObject {
    Q_OBJECT

private:
    QString helperPath() const {
#ifdef KAIRN_HELPER_BUILD_PATH
        return QStringLiteral(KAIRN_HELPER_BUILD_PATH);
#else
        return kairn::ProcessBrokerClient::resolveHelperBinary(false);
#endif
    }

private slots:
    void helperBinaryExistsAndLinksZeroGuiLibraries() {
        const QString bin = helperPath();
        QVERIFY2(QFileInfo::exists(bin), qPrintable("Missing helper binary: " + bin));
        QCOMPARE(kairn::ProcessBrokerClient::resolveHelperBinary(false, bin), bin);

        // Verify KAIRN_HELPER_PATH env override works.
        qputenv("KAIRN_HELPER_PATH", bin.toUtf8());
        QCOMPARE(kairn::ProcessBrokerClient::resolveHelperBinary(false), bin);
        qunsetenv("KAIRN_HELPER_PATH");

        // Verify kairn-helper does NOT link any Qt6 GUI/QML/Quick/Wayland/X11 libraries.
        QProcess ldd;
        ldd.start(QStringLiteral("/usr/bin/ldd"), {bin});
        QVERIFY(ldd.waitForStarted(5000));
        QVERIFY(ldd.waitForFinished(5000));
        const QString output = QString::fromUtf8(ldd.readAllStandardOutput());
        QVERIFY2(!output.contains(QStringLiteral("libQt6Gui")), qPrintable(output));
        QVERIFY2(!output.contains(QStringLiteral("libQt6Qml")), qPrintable(output));
        QVERIFY2(!output.contains(QStringLiteral("libQt6Quick")), qPrintable(output));
    }

    void fullEndToEndHelperAndBrokerWorkflow() {
        kairn::HermeticRepo fixture;
        QString initErr;
        QVERIFY2(fixture.init(&initErr), qPrintable(initErr));
        fixture.applyIsolatedEnvironment();

        kairn::ProcessBrokerClient broker(nullptr, helperPath());
        QList<kairn::RpcNotification> notifications;
        QObject::connect(&broker, &kairn::IBrokerClient::notificationReceived, this,
                         [&notifications](const kairn::RpcNotification &n) { notifications.append(n); });

        broker.connectUser(fixture.configPath());
        QVERIFY2(waitForConnected(broker), "Failed to connect ProcessBrokerClient to kairn-helper");
        QCOMPARE(broker.mode(), kairn::BrokerMode::User);
        QCOMPARE(broker.configPath(), fixture.configPath());
        QVERIFY(!broker.isUnlocking());

        // 1. helper.ping
        const auto pingResp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kPing));
        QVERIFY2(pingResp.ok, qPrintable(pingResp.error.message));
        const QJsonObject pingObj = pingResp.result.toObject();
        QCOMPARE(pingObj.value("ok").toBool(), true);
        QCOMPARE(pingObj.value("mode").toString(), QStringLiteral("user"));
        QCOMPARE(pingObj.value("configPath").toString(), fixture.configPath());
        const qint64 helperPid = pingObj.value("pid").toInteger();
        QVERIFY(helperPid > 0);

        // 2. repo.status
        const auto statusResp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kRepoStatus));
        QVERIFY2(statusResp.ok, qPrintable(statusResp.error.message));
        const kairn::RepoStatus repoStatus = kairn::RepoStatus::fromJson(statusResp.result.toObject());
        QVERIFY(repoStatus.connected);
        QCOMPARE(repoStatus.storageType, QStringLiteral("filesystem"));
        QCOMPARE(repoStatus.configFile, fixture.configPath());

        // 3. backup.start (Snapshot 1) + verify progress & finished notifications
        notifications.clear();
        const auto backup1Resp = callSync(
            broker, QString::fromLatin1(kairn::rpc::methods::kBackupStart),
            QJsonObject{
                {"paths", QJsonArray{fixture.sourceDirPath()}},
                {"description", QStringLiteral("initial-snap")},
            });
        QVERIFY2(backup1Resp.ok, qPrintable(backup1Resp.error.message));
        bool sawProgress = false;
        bool sawFinished = false;
        for (const auto &n : notifications) {
            if (n.method == QLatin1String(kairn::rpc::notifications::kJobProgress))
                sawProgress = true;
            if (n.method == QLatin1String(kairn::rpc::notifications::kJobFinished))
                sawFinished = true;
        }
        QVERIFY2(sawProgress, "Expected job.progress notification during backup.start");
        QVERIFY2(sawFinished, "Expected job.finished notification after backup.start");

        // 4. snapshot.list -> 1 snapshot
        const auto list1Resp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotList));
        QVERIFY2(list1Resp.ok, qPrintable(list1Resp.error.message));
        const QJsonArray snaps1 = list1Resp.result.toObject().value("snapshots").toArray();
        QCOMPARE(snaps1.size(), 1);
        const kairn::SnapshotInfo snap1 = kairn::SnapshotInfo::fromJson(snaps1.first().toObject());
        QVERIFY(!snap1.id.isEmpty());
        QVERIFY(!snap1.rootObjectId.isEmpty());
        QCOMPARE(snap1.sourcePath, fixture.sourceDirPath());
        QVERIFY(snap1.totalFileCount >= 5);

        // 5. snapshot.ls (root + subdirectory with spaces)
        const auto lsRootResp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotLs),
                                         QJsonObject{{"objectId", snap1.rootObjectId}});
        QVERIFY2(lsRootResp.ok, qPrintable(lsRootResp.error.message));
        QString spacesFileObjId;
        QString largeFileObjId;
        QString binFileObjId;
        bool sawSubDir = false;
        for (const QJsonValue &v : lsRootResp.result.toObject().value("entries").toArray()) {
            const kairn::DirEntry e = kairn::DirEntry::fromJson(v.toObject());
            if (e.name == QStringLiteral("file with spaces.txt"))
                spacesFileObjId = e.objectId;
            if (e.name == QStringLiteral("large.txt"))
                largeFileObjId = e.objectId;
            if (e.name == QStringLiteral("binary.bin"))
                binFileObjId = e.objectId;
            if (e.name == QStringLiteral("sub dir") && e.isDir())
                sawSubDir = true;
        }
        QVERIFY(!spacesFileObjId.isEmpty());
        QVERIFY(!largeFileObjId.isEmpty());
        QVERIFY(!binFileObjId.isEmpty());
        QVERIFY(sawSubDir);

        const auto lsSubResp = callSync(
            broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotLs),
            QJsonObject{{"objectId", snap1.rootObjectId + QStringLiteral("/sub dir")}, {"parentPath", QStringLiteral("sub dir")}});
        QVERIFY2(lsSubResp.ok, qPrintable(lsSubResp.error.message));
        bool sawNested = false;
        for (const QJsonValue &v : lsSubResp.result.toObject().value("entries").toArray()) {
            const kairn::DirEntry e = kairn::DirEntry::fromJson(v.toObject());
            if (e.name == QStringLiteral("nested file.txt"))
                sawNested = true;
        }
        QVERIFY(sawNested);

        // 6. snapshot.preview (text, >512KB capped truncation, binary detection)
        const auto prevTextResp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotPreview),
                                           QJsonObject{{"objectId", spacesFileObjId}});
        QVERIFY2(prevTextResp.ok, qPrintable(prevTextResp.error.message));
        QCOMPARE(prevTextResp.result.toObject().value("isBinary").toBool(), false);
        QCOMPARE(prevTextResp.result.toObject().value("truncated").toBool(), false);
        QCOMPARE(prevTextResp.result.toObject().value("content").toString(),
                 QStringLiteral("Spaces in filename v1\n"));

        const auto prevLargeResp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotPreview),
                                            QJsonObject{{"objectId", largeFileObjId}, {"maxBytes", 1024 * 1024}});
        QVERIFY2(prevLargeResp.ok, qPrintable(prevLargeResp.error.message));
        QCOMPARE(prevLargeResp.result.toObject().value("truncated").toBool(), true);
        QCOMPARE(prevLargeResp.result.toObject().value("sizeBytes").toInteger(), qint64(512 * 1024));

        const auto prevBinResp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotPreview),
                                          QJsonObject{{"objectId", binFileObjId}});
        QVERIFY2(prevBinResp.ok, qPrintable(prevBinResp.error.message));
        QCOMPARE(prevBinResp.result.toObject().value("isBinary").toBool(), true);
        const QByteArray decodedBin = QByteArray::fromBase64(prevBinResp.result.toObject().value("base64").toString().toLatin1());
        QCOMPARE(decodedBin.size(), 20);
        QVERIFY(decodedBin.startsWith("\x89PNG"));

        // 7. Modify & add files -> Snapshot 2
        QString writeErr;
        QVERIFY2(fixture.writeSourceFile(QStringLiteral("hello.txt"),
                                         QByteArrayLiteral("Hello from Kairn v2 modified\n"), &writeErr),
                 qPrintable(writeErr));
        QVERIFY2(fixture.writeSourceFile(QStringLiteral("added file.txt"),
                                         QByteArrayLiteral("Brand new file in snap 2\n"), &writeErr),
                 qPrintable(writeErr));

        const auto backup2Resp = callSync(
            broker, QString::fromLatin1(kairn::rpc::methods::kBackupStart),
            QJsonObject{{"paths", QJsonArray{fixture.sourceDirPath()}}});
        QVERIFY2(backup2Resp.ok, qPrintable(backup2Resp.error.message));

        const auto list2Resp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotList));
        QVERIFY2(list2Resp.ok, qPrintable(list2Resp.error.message));
        const QJsonArray snaps2 = list2Resp.result.toObject().value("snapshots").toArray();
        QCOMPARE(snaps2.size(), 2);

        kairn::SnapshotInfo snap2;
        for (const QJsonValue &v : snaps2) {
            const auto s = kairn::SnapshotInfo::fromJson(v.toObject());
            if (s.id != snap1.id)
                snap2 = s;
        }
        QVERIFY(!snap2.id.isEmpty());
        QVERIFY(snap2.rootObjectId != snap1.rootObjectId);

        // 8. snapshot.versions (changed file + unchanged nested file)
        const auto versionsResp = callSync(
            broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotVersions),
            QJsonObject{{"source", fixture.sourceDirPath()}, {"subpath", QStringLiteral("hello.txt")}});
        QVERIFY2(versionsResp.ok, qPrintable(versionsResp.error.message));
        const QJsonArray verArr = versionsResp.result.toObject().value("versions").toArray();
        QCOMPARE(verArr.size(), 2);
        const auto latestVer = kairn::FileVersion::fromJson(verArr.at(0).toObject());
        const auto olderVer = kairn::FileVersion::fromJson(verArr.at(1).toObject());
        QVERIFY(latestVer.objectId != olderVer.objectId);
        QVERIFY(latestVer.changedFromPrevious);

        const auto nestedVersionsResp = callSync(
            broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotVersions),
            QJsonObject{{"source", fixture.sourceDirPath()}, {"subpath", QStringLiteral("sub dir/nested file.txt")}});
        QVERIFY2(nestedVersionsResp.ok, qPrintable(nestedVersionsResp.error.message));
        const QJsonArray nestedVerArr = nestedVersionsResp.result.toObject().value("versions").toArray();
        QCOMPARE(nestedVerArr.size(), 2);
        QCOMPARE(kairn::FileVersion::fromJson(nestedVerArr.at(0).toObject()).changedFromPrevious, false);

        // 9. snapshot.diff
        const auto diffResp = callSync(
            broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotDiff),
            QJsonObject{{"snapshotA", snap1.rootObjectId}, {"snapshotB", snap2.rootObjectId}});
        QVERIFY2(diffResp.ok, qPrintable(diffResp.error.message));
        const kairn::DiffResult diff = kairn::DiffResult::fromJson(diffResp.result.toObject());
        QVERIFY2(diff.filesAdded >= 1, "Expected at least 1 added file in diff");
        QVERIFY2(diff.filesModified >= 1, "Expected at least 1 modified file in diff");

        // 10. Safe restore.run:
        // (a) Isolated directory restore of Snapshot 1
        const QString isolatedDest = QDir(fixture.restoreDirPath()).filePath(QStringLiteral("isolated-v1"));
        kairn::RestoreOptions isoOpts;
        isoOpts.objectId = snap1.rootObjectId;
        isoOpts.sourcePath = fixture.sourceDirPath();
        isoOpts.destinationPath = isolatedDest;
        isoOpts.overwriteExisting = false;
        isoOpts.skipExisting = true;
        const auto isoResp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kRestoreRun), isoOpts.toJson());
        QVERIFY2(isoResp.ok, qPrintable(isoResp.error.message));
        QCOMPARE(kairn::HermeticRepo::readFile(QDir(isolatedDest).filePath(QStringLiteral("hello.txt"))),
                 QByteArrayLiteral("Hello from Kairn v1\n"));
        QCOMPARE(kairn::HermeticRepo::readFile(QDir(isolatedDest).filePath(QStringLiteral("file with spaces.txt"))),
                 QByteArrayLiteral("Spaces in filename v1\n"));
        QCOMPARE(kairn::HermeticRepo::readFile(QDir(isolatedDest).filePath(QStringLiteral("sub dir/nested file.txt"))),
                 QByteArrayLiteral("Nested content v1\n"));

        // (b) Non-overwrite guard: existing file MUST NOT be overwritten
        const QString protectedDest = QDir(fixture.restoreDirPath()).filePath(QStringLiteral("protected"));
        QVERIFY(QDir().mkpath(protectedDest));
        {
            QFile sentinel(QDir(protectedDest).filePath(QStringLiteral("hello.txt")));
            QVERIFY(sentinel.open(QIODevice::WriteOnly | QIODevice::Truncate));
            sentinel.write("DO NOT OVERWRITE");
        }
        kairn::RestoreOptions noOverwriteOpts;
        noOverwriteOpts.objectId = snap1.rootObjectId;
        noOverwriteOpts.sourcePath = fixture.sourceDirPath();
        noOverwriteOpts.destinationPath = protectedDest;
        noOverwriteOpts.overwriteExisting = false;
        noOverwriteOpts.skipExisting = true;
        callSync(broker, QString::fromLatin1(kairn::rpc::methods::kRestoreRun), noOverwriteOpts.toJson());
        QCOMPARE(kairn::HermeticRepo::readFile(QDir(protectedDest).filePath(QStringLiteral("hello.txt"))),
                 QByteArrayLiteral("DO NOT OVERWRITE"));

        // (c) Overwrite WITHOUT confirmation -> blocked before calling kopia
        kairn::RestoreOptions unconfirmedOpts = noOverwriteOpts;
        unconfirmedOpts.overwriteExisting = true;
        unconfirmedOpts.overwriteConfirmed = false;
        const auto unconfResp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kRestoreRun),
                                         unconfirmedOpts.toJson());
        QVERIFY(!unconfResp.ok);
        QCOMPARE(unconfResp.error.code, kairn::rpc::kErrValidation);
        QCOMPARE(kairn::HermeticRepo::readFile(QDir(protectedDest).filePath(QStringLiteral("hello.txt"))),
                 QByteArrayLiteral("DO NOT OVERWRITE"));

        // (d) Atomic overwrite WITH explicit confirmation -> succeeds and updates file
        kairn::RestoreOptions confirmedOpts = noOverwriteOpts;
        confirmedOpts.overwriteExisting = true;
        confirmedOpts.overwriteConfirmed = true;
        confirmedOpts.writeAtomically = true;
        const auto confResp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kRestoreRun),
                                       confirmedOpts.toJson());
        QVERIFY2(confResp.ok, qPrintable(confResp.error.message));
        QCOMPARE(kairn::HermeticRepo::readFile(QDir(protectedDest).filePath(QStringLiteral("hello.txt"))),
                 QByteArrayLiteral("Hello from Kairn v1\n"));

        // 11. policy.show + policy.set round-trip
        const auto polShow1 = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kPolicyShow),
                                       QJsonObject{{"target", QStringLiteral("global")}});
        QVERIFY2(polShow1.ok, qPrintable(polShow1.error.message));

        const auto polSetResp = callSync(
            broker, QString::fromLatin1(kairn::rpc::methods::kPolicySet),
            QJsonObject{
                {"target", QStringLiteral("global")},
                {"keepLatest", 5},
                {"keepDaily", 14},
                {"addIgnore", QJsonArray{QStringLiteral("*.tmp"), QStringLiteral("node_modules")}},
            });
        QVERIFY2(polSetResp.ok, qPrintable(polSetResp.error.message));
        const auto updatedPol = kairn::PolicyConfig::fromJson(polSetResp.result.toObject());
        QCOMPARE(updatedPol.keepLatest, 5);
        QCOMPARE(updatedPol.keepDaily, 14);
        QVERIFY(updatedPol.ignoreRules.contains(QStringLiteral("*.tmp")));
        QVERIFY(updatedPol.ignoreRules.contains(QStringLiteral("node_modules")));

        const auto polShow2 = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kPolicyShow),
                                       QJsonObject{{"target", QStringLiteral("global")}});
        QVERIFY2(polShow2.ok, qPrintable(polShow2.error.message));
        const auto roundTripPol = kairn::PolicyConfig::fromJson(polShow2.result.toObject());
        QCOMPARE(roundTripPol.keepLatest, 5);
        QCOMPARE(roundTripPol.keepDaily, 14);
        QVERIFY(roundTripPol.ignoreRules.contains(QStringLiteral("*.tmp")));

        // 12. snapshot.estimate, content.stats, blob.stats, maintenance.info, snapshot.verify (0%)
        const auto estResp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotEstimate),
                                      QJsonObject{{"sourcePath", fixture.sourceDirPath()}});
        QVERIFY2(estResp.ok, qPrintable(estResp.error.message));
        const auto est = kairn::EstimateResult::fromJson(estResp.result.toObject());
        QVERIFY(est.includedFiles >= 6);
        QVERIFY(est.includedBytes > 0);

        const auto cStatsResp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kContentStats));
        QVERIFY2(cStatsResp.ok, qPrintable(cStatsResp.error.message));
        const auto cStats = kairn::StorageStats::fromJson(cStatsResp.result.toObject());
        QVERIFY(cStats.contentCount > 0);
        QVERIFY(cStats.packedBytes > 0);

        const auto bStatsResp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kBlobStats));
        QVERIFY2(bStatsResp.ok, qPrintable(bStatsResp.error.message));
        const auto bStats = kairn::StorageStats::fromJson(bStatsResp.result.toObject());
        QVERIFY(bStats.blobCount > 0);
        QVERIFY(bStats.storedBlobBytes > 0);

        const auto maintResp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kMaintenanceInfo));
        QVERIFY2(maintResp.ok, qPrintable(maintResp.error.message));
        const auto maint = kairn::MaintenanceInfo::fromJson(maintResp.result.toObject());
        QVERIFY(!maint.owner.isEmpty());

        // Verify egress guard blocks >0% without confirmation
        const auto verifyBlocked = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotVerify),
                                            QJsonObject{{"verifyFilesPercent", 10.0}});
        QVERIFY(!verifyBlocked.ok);
        QCOMPARE(verifyBlocked.error.code, kairn::rpc::kErrValidation);

        // Verify 0% metadata-only succeeds
        const auto verifyOk = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotVerify),
                                       QJsonObject{{"verifyFilesPercent", 0.0}});
        QVERIFY2(verifyOk.ok, qPrintable(verifyOk.error.message));
        QCOMPARE(verifyOk.result.toObject().value("errorCount").toInt(-1), 0);

        // 13. snapshot.pin + snapshot.delete confirmation guard
        const auto pinResp = callSync(
            broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotPin),
            QJsonObject{{"manifestId", snap1.id}, {"add", QJsonArray{QStringLiteral("keep-test")}}});
        QVERIFY2(pinResp.ok, qPrintable(pinResp.error.message));

        // Re-list because Kopia creates a new manifest ID when pins are updated.
        const auto listAfterPin = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotList));
        QVERIFY2(listAfterPin.ok, qPrintable(listAfterPin.error.message));
        QString pinnedManifestId;
        for (const QJsonValue &v : listAfterPin.result.toObject().value("snapshots").toArray()) {
            const auto s = kairn::SnapshotInfo::fromJson(v.toObject());
            if (s.pins.contains(QStringLiteral("keep-test")))
                pinnedManifestId = s.id;
        }
        QVERIFY2(!pinnedManifestId.isEmpty(), "Expected pinned snapshot with pin 'keep-test'");

        // Delete without confirmManifestId -> rejected
        const auto delNoConfirm = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotDelete),
                                           QJsonObject{{"manifestId", pinnedManifestId}});
        QVERIFY(!delNoConfirm.ok);
        QCOMPARE(delNoConfirm.error.code, kairn::rpc::kErrValidation);

        // Delete with wrong confirmManifestId -> rejected
        const auto delWrongConfirm = callSync(
            broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotDelete),
            QJsonObject{{"manifestId", pinnedManifestId}, {"confirmManifestId", QStringLiteral("wrongid123")}});
        QVERIFY(!delWrongConfirm.ok);
        QCOMPARE(delWrongConfirm.error.code, kairn::rpc::kErrValidation);

        // Delete with matching confirmManifestId -> succeeds
        const auto delOk = callSync(
            broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotDelete),
            QJsonObject{{"manifestId", pinnedManifestId}, {"confirmManifestId", pinnedManifestId}});
        QVERIFY2(delOk.ok, qPrintable(delOk.error.message));

        const auto listAfterDel = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotList));
        QVERIFY2(listAfterDel.ok, qPrintable(listAfterDel.error.message));
        QCOMPARE(listAfterDel.result.toObject().value("snapshots").toArray().size(), 1);

        // 14. Input validation rejections (flag injection, path traversal, control chars, unknown method)
        const auto flagInj = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotLs),
                                      QJsonObject{{"objectId", QStringLiteral("-foo")}});
        QVERIFY(!flagInj.ok);
        QCOMPARE(flagInj.error.code, kairn::rpc::kErrValidation);

        const auto traversal = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotLs),
                                        QJsonObject{{"objectId", QStringLiteral("k12345/../etc/passwd")}});
        QVERIFY(!traversal.ok);
        QCOMPARE(traversal.error.code, kairn::rpc::kErrValidation);

        const auto ctrlChars = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotEstimate),
                                        QJsonObject{{"sourcePath", QStringLiteral("/tmp/foo\n--bar")}});
        QVERIFY(!ctrlChars.ok);
        QCOMPARE(ctrlChars.error.code, kairn::rpc::kErrValidation);

        const auto unknownMethod = callSync(broker, QStringLiteral("shell.exec"), QJsonObject{{"cmd", "id"}});
        QVERIFY(!unknownMethod.ok);
        QCOMPARE(unknownMethod.error.code, kairn::rpc::kErrMethodNotFound);

        // 15. Clean EOF shutdown (helper exits promptly with zero leaked processes)
        broker.disconnectBroker();
        QVERIFY(!broker.isConnected());
        QCOMPARE(broker.mode(), kairn::BrokerMode::Disconnected);

        bool exited = false;
        for (int i = 0; i < 40; ++i) {
            if (::kill(static_cast<pid_t>(helperPid), 0) != 0 && errno == ESRCH) {
                exited = true;
                break;
            }
            QTest::qWait(50);
        }
        QVERIFY2(exited, "Expected kairn-helper process to exit cleanly on stdin EOF");
    }

    void auxiliaryOperationsPolicyConfigRoundTripAndAtomics() {
        kairn::HermeticRepo fixture;
        QString initErr;
        QVERIFY2(fixture.init(&initErr), qPrintable(initErr));
        fixture.applyIsolatedEnvironment();

        kairn::ProcessBrokerClient broker(nullptr, helperPath());

        // Disconnected call fails cleanly with kErrUnauthorized.
        const auto disconnResp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kPing));
        QVERIFY(!disconnResp.ok);
        QCOMPARE(disconnResp.error.code, kairn::rpc::kErrUnauthorized);

        // Invalid config path emits brokerError without spawning helper.
        QSignalSpy errSpy(&broker, &kairn::IBrokerClient::brokerError);
        broker.connectUser(QStringLiteral("../relative/bad.config"));
        QCOMPARE(errSpy.count(), 1);
        QVERIFY(!broker.isConnected());

        // Connect cleanly to hermetic repo.
        broker.connectUser(fixture.configPath());
        QVERIFY2(waitForConnected(broker), "Failed to connect broker for auxiliary tests");

        // Full PolicyConfig::toJson() round-trip (matches Backend::savePolicy()).
        const auto showResp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kPolicyShow),
                                       QJsonObject{{"target", QStringLiteral("global")}});
        QVERIFY2(showResp.ok, qPrintable(showResp.error.message));
        kairn::PolicyConfig pol = kairn::PolicyConfig::fromJson(showResp.result.toObject());
        pol.keepLatest = 7;
        pol.ignoreRules = {QStringLiteral("*.bak"), QStringLiteral(".cache/")};
        const auto setPolResp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kPolicySet), pol.toJson());
        QVERIFY2(setPolResp.ok, qPrintable(setPolResp.error.message));
        const auto savedPol = kairn::PolicyConfig::fromJson(setPolResp.result.toObject());
        QCOMPARE(savedPol.keepLatest, 7);
        QVERIFY(savedPol.ignoreRules.contains(QStringLiteral("*.bak")));

        // policy.list
        const auto polListResp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kPolicyList));
        QVERIFY2(polListResp.ok, qPrintable(polListResp.error.message));
        QVERIFY(!polListResp.result.toObject().value("policies").toArray().isEmpty());

        // maintenance.run (quick)
        const auto maintRunResp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kMaintenanceRun),
                                           QJsonObject{{"full", false}});
        QVERIFY2(maintRunResp.ok, qPrintable(maintRunResp.error.message));

        // failure.log with secret redaction & failure classification
        const QString tempFailLog = QDir(fixture.rootPath()).filePath(QStringLiteral("test-failure.log"));
        {
            QFile f(tempFailLog);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write("ERROR: Missing NAS subpath /mnt/synology/missing\n"
                    "KOPIA_PASSWORD=super-secret-value-999\n"
                    "Authorization: Bearer tok_secret_xyz\n");
        }
        const auto failLogResp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kFailureLog),
                                          QJsonObject{{"path", tempFailLog}});
        QVERIFY2(failLogResp.ok, qPrintable(failLogResp.error.message));
        const QJsonObject failObj = failLogResp.result.toObject();
        QCOMPARE(failObj.value("exists").toBool(), true);
        const QString redacted = failObj.value("content").toString();
        QVERIFY(!redacted.contains(QStringLiteral("super-secret-value-999")));
        QVERIFY(!redacted.contains(QStringLiteral("tok_secret_xyz")));
        QVERIFY(redacted.contains(QStringLiteral("[REDACTED]")));

        // sources.apply on a temp copy of a wrapper script (NEVER touches /usr/local/bin/kopia-backup)
        const QString tempWrapper = QDir(fixture.rootPath()).filePath(QStringLiteral("kopia-backup-test"));
        const QString tempBackupDir = QDir(fixture.rootPath()).filePath(QStringLiteral("wrapper-backups"));
        {
            QFile f(tempWrapper);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write("#!/usr/bin/env bash\n"
                    "set -euo pipefail\n"
                    "CONFIG=\"/tmp/repo.config\"\n"
                    "LOCAL_PATHS=(\n"
                    "  \"/home\"\n"
                    ")\n"
                    "SYNOLOGY_HOST=\"192.168.10.20\"\n"
                    "SYNOLOGY_MOUNT=\"/mnt/synology\"\n"
                    "SYNOLOGY_SOURCE=\"192.168.10.20:/volume1/homes\"\n"
                    "SYNOLOGY_PATHS=(\n"
                    "  \"/mnt/synology/alex/Drive/Projects\"\n"
                    ")\n"
                    "/usr/bin/kopia snapshot create --config-file=\"${CONFIG}\" \"${LOCAL_PATHS[@]}\"\n");
            f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
                             | QFileDevice::ReadGroup | QFileDevice::ExeGroup);
        }
        const auto srcApplyResp = callSync(
            broker, QString::fromLatin1(kairn::rpc::methods::kSourcesApply),
            QJsonObject{
                {"wrapperPath", tempWrapper},
                {"backupDir", tempBackupDir},
                {"localPaths", QJsonArray{QStringLiteral("/home"), QStringLiteral("/etc")}},
                {"synologyPaths", QJsonArray{QStringLiteral("/mnt/synology/alex/Drive/Projects"),
                                             QStringLiteral("/mnt/synology/alex/Drive/Family Camera Uploads 2")}},
            });
        QVERIFY2(srcApplyResp.ok, qPrintable(srcApplyResp.error.message));
        const QString updatedScript = QString::fromUtf8(kairn::HermeticRepo::readFile(tempWrapper));
        QVERIFY(updatedScript.contains(QStringLiteral("/etc")));
        QVERIFY(updatedScript.contains(QStringLiteral("Family Camera Uploads 2")));

        // schedule.apply using dropInDirOverride inside QTemporaryDir (NEVER touches /etc/systemd)
        const QString tempDropInDir = QDir(fixture.rootPath()).filePath(QStringLiteral("timer.d"));
        const auto schedResp = callSync(
            broker, QString::fromLatin1(kairn::rpc::methods::kScheduleApply),
            QJsonObject{
                {"timerName", QStringLiteral("kopia-backup.timer")},
                {"onCalendar", QStringLiteral("*-*-* 04:30:00")},
                {"randomizedDelay", QStringLiteral("10m")},
                {"persistent", true},
                {"dropInDirOverride", tempDropInDir},
            });
        QVERIFY2(schedResp.ok, qPrintable(schedResp.error.message));
        const QString dropInContent = QString::fromUtf8(
            kairn::HermeticRepo::readFile(QDir(tempDropInDir).filePath(QStringLiteral("kairn-override.conf"))));
        QVERIFY(dropInContent.contains(QStringLiteral("OnCalendar=*-*-* 04:30:00")));

        broker.disconnectBroker();
    }

    void previewImagesTextBinariesAndOversizedHandling() {
        kairn::HermeticRepo fixture;
        QString initErr;
        QVERIFY2(fixture.init(&initErr), qPrintable(initErr));
        fixture.applyIsolatedEnvironment();

        // Create a real high-detail JPEG > 512 KB (verifying the 16 MB image cap works without truncation)
        QImage jpegImg(1200, 900, QImage::Format_RGB32);
        for (int y = 0; y < jpegImg.height(); ++y) {
            QRgb *row = reinterpret_cast<QRgb *>(jpegImg.scanLine(y));
            for (int x = 0; x < jpegImg.width(); ++x) {
                const int r = (x * 17 + y * 31 + ((x ^ y) & 0x7F)) & 0xFF;
                const int g = (x * 29 + y * 13 + ((x * y) & 0x7F)) & 0xFF;
                const int b = (x * 7 + y * 43 + ((x + y) & 0xFF)) & 0xFF;
                row[x] = qRgb(r, g, b);
            }
        }
        QByteArray jpegBytes;
        {
            QBuffer buf(&jpegBytes);
            QVERIFY(buf.open(QIODevice::WriteOnly));
            QVERIFY(jpegImg.save(&buf, "JPEG", 98));
        }
        QVERIFY2(jpegBytes.size() > 512 * 1024,
                 qPrintable(QStringLiteral("Expected JPEG > 512KB, got %1").arg(jpegBytes.size())));

        // Create a real valid PNG image
        QImage pngImg(64, 48, QImage::Format_ARGB32);
        pngImg.fill(QColor(40, 120, 210));
        QByteArray pngBytes;
        {
            QBuffer buf(&pngBytes);
            QVERIFY(buf.open(QIODevice::WriteOnly));
            QVERIFY(pngImg.save(&buf, "PNG"));
        }
        QVERIFY(pngBytes.size() >= 64);

        // Create a non-image binary PDF stub with NUL bytes
        const QByteArray pdfBytes("%PDF-1.7\n%\xE2\xE3\xCF\xD3\n\x00\x01\x02\x03 binary payload", 40);

        QString writeErr;
        QVERIFY2(fixture.writeSourceFile(QStringLiteral("photos/sample-photo.jpg"), jpegBytes, &writeErr),
                 qPrintable(writeErr));
        QVERIFY2(fixture.writeSourceFile(QStringLiteral("photos/badge.png"), pngBytes, &writeErr),
                 qPrintable(writeErr));
        QVERIFY2(fixture.writeSourceFile(QStringLiteral("document.pdf"), pdfBytes, &writeErr),
                 qPrintable(writeErr));

        kairn::ProcessBrokerClient broker(nullptr, helperPath());
        broker.connectUser(fixture.configPath());
        QVERIFY2(waitForConnected(broker), "Failed to connect broker for preview tests");

        const auto backupResp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kBackupStart),
                                         QJsonObject{{"paths", QJsonArray{fixture.sourceDirPath()}}});
        QVERIFY2(backupResp.ok, qPrintable(backupResp.error.message));

        const auto listResp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotList));
        QVERIFY2(listResp.ok, qPrintable(listResp.error.message));
        const auto snap = kairn::SnapshotInfo::fromJson(
            listResp.result.toObject().value(QStringLiteral("snapshots")).toArray().first().toObject());
        QVERIFY(!snap.rootObjectId.isEmpty());

        // Resolve nested photos/ directory entries
        const auto lsPhotos = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotLs),
                                       QJsonObject{{"objectId", snap.rootObjectId + QStringLiteral("/photos")},
                                                   {"parentPath", QStringLiteral("photos")}});
        QVERIFY2(lsPhotos.ok, qPrintable(lsPhotos.error.message));
        QString jpgObjId;
        QString pngObjId;
        for (const QJsonValue &v : lsPhotos.result.toObject().value(QStringLiteral("entries")).toArray()) {
            const auto e = kairn::DirEntry::fromJson(v.toObject());
            if (e.name == QStringLiteral("sample-photo.jpg"))
                jpgObjId = e.objectId;
            if (e.name == QStringLiteral("badge.png"))
                pngObjId = e.objectId;
        }
        QVERIFY(!jpgObjId.isEmpty());
        QVERIFY(!pngObjId.isEmpty());

        // Resolve root document.pdf and hello.txt
        const auto lsRoot = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotLs),
                                     QJsonObject{{"objectId", snap.rootObjectId}});
        QVERIFY2(lsRoot.ok, qPrintable(lsRoot.error.message));
        QString pdfObjId;
        QString textObjId;
        for (const QJsonValue &v : lsRoot.result.toObject().value(QStringLiteral("entries")).toArray()) {
            const auto e = kairn::DirEntry::fromJson(v.toObject());
            if (e.name == QStringLiteral("document.pdf"))
                pdfObjId = e.objectId;
            if (e.name == QStringLiteral("hello.txt"))
                textObjId = e.objectId;
        }
        QVERIFY(!pdfObjId.isEmpty());
        QVERIFY(!textObjId.isEmpty());

        // 1. Real >512KB JPEG preview -> full dataUri, isImage=true, not truncated, decodes back identically
        const auto jpgResp = callSync(
            broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotPreview),
            QJsonObject{{"objectId", jpgObjId}, {"fileName", QStringLiteral("sample-photo.jpg")}});
        QVERIFY2(jpgResp.ok, qPrintable(jpgResp.error.message));
        const QJsonObject jpgObj = jpgResp.result.toObject();
        QCOMPARE(jpgObj.value(QStringLiteral("isImage")).toBool(), true);
        QCOMPARE(jpgObj.value(QStringLiteral("mimeType")).toString(), QStringLiteral("image/jpeg"));
        QCOMPARE(jpgObj.value(QStringLiteral("truncated")).toBool(), false);
        QCOMPARE(jpgObj.value(QStringLiteral("tooLarge")).toBool(), false);
        QCOMPARE(jpgObj.value(QStringLiteral("size")).toInteger(), static_cast<qint64>(jpegBytes.size()));
        const QString jpgUri = jpgObj.value(QStringLiteral("dataUri")).toString();
        QVERIFY(jpgUri.startsWith(QStringLiteral("data:image/jpeg;base64,")));
        const QByteArray decodedJpg = QByteArray::fromBase64(jpgUri.mid(QStringLiteral("data:image/jpeg;base64,").size()).toLatin1());
        QCOMPARE(decodedJpg, jpegBytes);
        QImage decodedImg;
        QVERIFY(decodedImg.loadFromData(decodedJpg, "JPEG"));
        QCOMPARE(decodedImg.size(), QSize(1200, 900));

        // 2. Real PNG preview WITHOUT fileName hint -> detected via magic bytes alone
        const auto pngResp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotPreview),
                                      QJsonObject{{"objectId", pngObjId}});
        QVERIFY2(pngResp.ok, qPrintable(pngResp.error.message));
        const QJsonObject pngObj = pngResp.result.toObject();
        QCOMPARE(pngObj.value(QStringLiteral("isImage")).toBool(), true);
        QCOMPARE(pngObj.value(QStringLiteral("mimeType")).toString(), QStringLiteral("image/png"));
        QCOMPARE(pngObj.value(QStringLiteral("tooLarge")).toBool(), false);
        const QString pngUri = pngObj.value(QStringLiteral("dataUri")).toString();
        QVERIFY(pngUri.startsWith(QStringLiteral("data:image/png;base64,")));
        const QByteArray decodedPng = QByteArray::fromBase64(pngUri.mid(QStringLiteral("data:image/png;base64,").size()).toLatin1());
        QCOMPARE(decodedPng, pngBytes);

        // 3. Text file preview
        const auto txtResp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotPreview),
                                      QJsonObject{{"objectId", textObjId}, {"fileName", QStringLiteral("hello.txt")}});
        QVERIFY2(txtResp.ok, qPrintable(txtResp.error.message));
        const QJsonObject txtObj = txtResp.result.toObject();
        QCOMPARE(txtObj.value(QStringLiteral("isImage")).toBool(), false);
        QCOMPARE(txtObj.value(QStringLiteral("isBinary")).toBool(), false);
        QCOMPARE(txtObj.value(QStringLiteral("mimeType")).toString(), QStringLiteral("text/plain"));
        QCOMPARE(txtObj.value(QStringLiteral("content")).toString(), QStringLiteral("Hello from Kairn v1\n"));

        // 4. Non-image binary file (PDF) -> isBinary=true, isImage=false, empty content & dataUri
        const auto pdfResp = callSync(broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotPreview),
                                      QJsonObject{{"objectId", pdfObjId}, {"fileName", QStringLiteral("document.pdf")}});
        QVERIFY2(pdfResp.ok, qPrintable(pdfResp.error.message));
        const QJsonObject pdfObj = pdfResp.result.toObject();
        QCOMPARE(pdfObj.value(QStringLiteral("isImage")).toBool(), false);
        QCOMPARE(pdfObj.value(QStringLiteral("isBinary")).toBool(), true);
        QCOMPARE(pdfObj.value(QStringLiteral("mimeType")).toString(), QStringLiteral("application/pdf"));
        QVERIFY(pdfObj.value(QStringLiteral("content")).toString().isEmpty());
        QVERIFY(pdfObj.value(QStringLiteral("dataUri")).toString().isEmpty());

        // 5a. Oversized image detected during streaming (cap lowered via maxImageBytes)
        const auto overStreamResp = callSync(
            broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotPreview),
            QJsonObject{{"objectId", jpgObjId},
                        {"fileName", QStringLiteral("sample-photo.jpg")},
                        {"maxImageBytes", 4096}});
        QVERIFY2(overStreamResp.ok, qPrintable(overStreamResp.error.message));
        const QJsonObject overStreamObj = overStreamResp.result.toObject();
        QCOMPARE(overStreamObj.value(QStringLiteral("isImage")).toBool(), true);
        QCOMPARE(overStreamObj.value(QStringLiteral("tooLarge")).toBool(), true);
        QCOMPARE(overStreamObj.value(QStringLiteral("truncated")).toBool(), true);
        QVERIFY(overStreamObj.value(QStringLiteral("dataUri")).toString().isEmpty());

        // 5b. Oversized image short-circuited via expectedSize > 16 MB
        const qint64 twentyMb = 20LL * 1024 * 1024;
        const auto overFastResp = callSync(
            broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotPreview),
            QJsonObject{{"objectId", jpgObjId},
                        {"fileName", QStringLiteral("huge-photo.jpg")},
                        {"expectedSize", twentyMb}});
        QVERIFY2(overFastResp.ok, qPrintable(overFastResp.error.message));
        const QJsonObject overFastObj = overFastResp.result.toObject();
        QCOMPARE(overFastObj.value(QStringLiteral("isImage")).toBool(), true);
        QCOMPARE(overFastObj.value(QStringLiteral("tooLarge")).toBool(), true);
        QCOMPARE(overFastObj.value(QStringLiteral("size")).toInteger(), twentyMb);
        QVERIFY(overFastObj.value(QStringLiteral("dataUri")).toString().isEmpty());

        // 6. Error handling (non-existent objectId + invalid flag-like objectId)
        const auto missingResp = callSync(
            broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotPreview),
            QJsonObject{{"objectId", QStringLiteral("k00000000000000000000000000000000")}});
        QVERIFY(!missingResp.ok);
        QCOMPARE(missingResp.error.code, kairn::rpc::kErrKopiaFailed);
        QVERIFY(!missingResp.error.message.isEmpty());

        const auto invalidResp = callSync(
            broker, QString::fromLatin1(kairn::rpc::methods::kSnapshotPreview),
            QJsonObject{{"objectId", QStringLiteral("--evil-flag")}});
        QVERIFY(!invalidResp.ok);
        QCOMPARE(invalidResp.error.code, kairn::rpc::kErrValidation);

        broker.disconnectBroker();
    }
};

QTEST_MAIN(KairnIntegrationTests)
#include "integration_tests.moc"
