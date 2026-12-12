#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "broker_client.h"
#include "chart_item.h"
#include "cli.h"
#include "filepicker.h"
#include "theme.h"
#include "translator.h"

namespace {

QQuickItem *findItem(QQuickItem *from, const QString &name) {
    if (!from)
        return nullptr;
    if (from->objectName() == name)
        return from;
    for (auto *child : from->childItems()) {
        if (auto *found = findItem(child, name))
            return found;
    }
    return nullptr;
}

class FakeBrokerClient : public kairn::IBrokerClient {
    Q_OBJECT

public:
    explicit FakeBrokerClient(QObject *parent = nullptr) : IBrokerClient(parent) {}

    kairn::BrokerMode mode() const override { return m_mode; }
    bool isConnected() const override { return m_connected; }
    bool isUnlocking() const override { return false; }
    QString configPath() const override { return m_configPath; }

    void connectUser(const QString &configPath) override {
        m_configPath = configPath;
        m_mode = kairn::BrokerMode::User;
        m_connected = true;
        emit modeChanged(m_mode);
        emit connectedChanged(true);
    }

    void connectSystem(const QString &configPath, const QString &polkitReason = {}) override {
        lastPolkitReason = polkitReason;
        m_configPath = configPath;
        m_mode = kairn::BrokerMode::System;
        m_connected = true;
        emit modeChanged(m_mode);
        emit connectedChanged(true);
    }

    void disconnectBroker() override {
        m_mode = kairn::BrokerMode::Disconnected;
        m_connected = false;
        emit modeChanged(m_mode);
        emit connectedChanged(false);
    }

    qint64 call(const QString &method, const QJsonObject &params, Callback callback) override {
        calledMethods << method;
        lastParams.insert(method, params);
        const qint64 id = ++m_id;
        if (method == QLatin1String(kairn::rpc::methods::kSnapshotPreview) && deferPreview) {
            pendingPreviewId = id;
            pendingPreviewCallback = std::move(callback);
            return id;
        }
        if (callback) {
            QJsonValue res = QJsonObject{};
            if (method == QLatin1String(kairn::rpc::methods::kRepoStatus)) {
                kairn::RepoStatus s;
                s.connected = true;
                s.storageType = QStringLiteral("s3");
                s.storageDescription = QStringLiteral("Fake S3 Bucket");
                s.encryptionAlgorithm = QStringLiteral("AES256-GCM");
                res = s.toJson();
            } else if (method == QLatin1String(kairn::rpc::methods::kSnapshotList)) {
                res = QJsonObject{{"snapshots", QJsonArray{}}};
            } else if (method == QLatin1String(kairn::rpc::methods::kSnapshotEstimate)) {
                kairn::EstimateResult est;
                est.sourcePath = params.value(QStringLiteral("sourcePath")).toString();
                est.includedFiles = 512;
                est.includedBytes = 420LL * 1024 * 1024;
                est.excludedFiles = 18;
                est.excludedBytes = 12LL * 1024 * 1024;
                est.estimatedUploadTime = QStringLiteral("~12s");
                res = est.toJson();
            } else if (method == QLatin1String(kairn::rpc::methods::kPolicyShow)) {
                kairn::PolicyConfig pol;
                pol.target = params.value(QStringLiteral("target")).toString(QStringLiteral("global"));
                pol.isGlobal = (pol.target == QStringLiteral("global"));
                res = pol.toJson();
            }
            callback(kairn::RpcResponse::success(id, res));
        }
        return id;
    }

    void resolvePendingPreview(const kairn::RpcResponse &resp) {
        if (pendingPreviewCallback) {
            auto cb = std::move(pendingPreviewCallback);
            pendingPreviewCallback = nullptr;
            cb(resp);
        }
    }

    void setInactivityTimeoutMs(int) override {}
    void setJobActive(bool active) override { jobActiveObserved = active; }

    QStringList calledMethods;
    QHash<QString, QJsonObject> lastParams;
    QString lastPolkitReason;
    bool jobActiveObserved = false;
    bool deferPreview = false;
    qint64 pendingPreviewId = 0;
    Callback pendingPreviewCallback;

private:
    kairn::BrokerMode m_mode = kairn::BrokerMode::Disconnected;
    bool m_connected = false;
    QString m_configPath;
    qint64 m_id = 0;
};

class FakeFilePicker : public IFilePicker {
    Q_OBJECT

public:
    explicit FakeFilePicker(QObject *parent = nullptr) : IFilePicker(parent) {}

    QString nextDirectory;
    QString nextOpenFile;
    QString nextSaveFile;
    int openDirectoryCalls = 0;

    void openFile(const QString &, const QString &, const QStringList &, const QString &) override {
        if (!nextOpenFile.isEmpty())
            emit fileOpened(nextOpenFile);
        else
            emit cancelled();
    }

    void openDirectory(const QString &, const QString &) override {
        ++openDirectoryCalls;
        if (!nextDirectory.isEmpty())
            emit directoryOpened(nextDirectory);
        else
            emit cancelled();
    }

    void saveFile(const QString &, const QString &, const QString &, const QStringList &, const QString &) override {
        if (!nextSaveFile.isEmpty())
            emit fileSaved(nextSaveFile);
        else
            emit cancelled();
    }
};

struct LoadedWindow {
    QTemporaryDir tempDir;
    std::unique_ptr<Translator> translator;
    std::unique_ptr<Theme> theme;
    std::unique_ptr<QQmlApplicationEngine> engine;
    QStringList warnings;
    QQuickWindow *window = nullptr;

    bool load(Backend *backend, const QString &language = QStringLiteral("en")) {
        if (language != QStringLiteral("en")) {
            QFile f(tempDir.path() + "/language");
            if (f.open(QIODevice::WriteOnly))
                f.write(language.toUtf8());
        }
        translator = std::make_unique<Translator>(tempDir.path() + "/language");
        QCoreApplication::installTranslator(translator.get());
        theme = std::make_unique<Theme>(tempDir.path());
        engine = std::make_unique<QQmlApplicationEngine>();
        QObject::connect(engine.get(), &QQmlEngine::warnings, engine.get(), [this](const QList<QQmlError> &errs) {
            for (const auto &e : errs)
                warnings << e.toString();
        });
        engine->rootContext()->setContextProperty(QStringLiteral("translator"), translator.get());
        engine->rootContext()->setContextProperty(QStringLiteral("theme"), theme.get());
        engine->rootContext()->setContextProperty(QStringLiteral("backend"), backend);
        engine->load(QUrl(QStringLiteral("qrc:/Main.qml")));
        if (engine->rootObjects().isEmpty())
            return false;
        window = qobject_cast<QQuickWindow *>(engine->rootObjects().first());
        if (!window)
            return false;
        if (!QTest::qWaitForWindowExposed(window))
            return false;
        window->requestActivate();
        return QTest::qWaitForWindowActive(window);
    }

    ~LoadedWindow() {
        engine.reset();
        if (translator)
            QCoreApplication::removeTranslator(translator.get());
    }
};

} // namespace

class KairnUiTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QQuickStyle::setStyle(QStringLiteral("Material"));
        qmlRegisterType<kairn::StorageChartItem>("Kairn", 1, 0, "StorageChartItem");
    }

    void allFiveViewsAndAccentContrast() {
        Backend backend(nullptr, nullptr, true, QStringLiteral("healthy"));
        LoadedWindow ui;
        QVERIFY(ui.load(&backend));

        // Verify highlighted primary button uses theme.accentForeground
        auto *backupBtn = findItem(ui.window->contentItem(), QStringLiteral("backupNowButton"));
        QVERIFY(backupBtn);
        auto *contentItem = backupBtn->property("contentItem").value<QQuickItem *>();
        QVERIFY(contentItem);
        QCOMPARE(contentItem->property("color").value<QColor>(), ui.theme->accentForeground());

        // Navigate all 5 primary views via 1..5 shortcuts
        auto *stack = findItem(ui.window->contentItem(), QStringLiteral("pageStack"));
        QVERIFY(stack);
        QCOMPARE(stack->property("currentIndex").toInt(), 0);

        for (int i = 1; i <= 5; ++i) {
            QTest::keyClick(ui.window, Qt::Key('0' + i));
            QTRY_COMPARE(stack->property("currentIndex").toInt(), i - 1);
        }

        QVERIFY2(ui.warnings.isEmpty(), qPrintable(ui.warnings.join('\n')));
    }

    void lockedVsUnlockedAndBrokerIntegration() {
        // 1. Demo locked state
        Backend demoLocked(nullptr, nullptr, true, QStringLiteral("locked"));
        LoadedWindow ui;
        QVERIFY(ui.load(&demoLocked));

        QVERIFY(!demoLocked.unlocked());
        auto *unlockBar = findItem(ui.window->contentItem(), QStringLiteral("inlineUnlockBar"));
        QVERIFY(unlockBar);
        QVERIFY(unlockBar->isVisible());

        QTest::keyClick(ui.window, 'U');
        QTRY_VERIFY(demoLocked.unlocked());
        QTRY_VERIFY(!unlockBar->isVisible());

        QVERIFY2(ui.warnings.isEmpty(), qPrintable(ui.warnings.join('\n')));

        // 2. Real Broker injection test (non-demo)
        FakeBrokerClient broker;
        FakeFilePicker picker;
        Backend live(&broker, &picker, false);
        QVERIFY(!broker.isConnected());
        live.unlockRepository();
        QVERIFY(broker.isConnected());
        QVERIFY(live.unlocked());
        QVERIFY(broker.calledMethods.contains(QLatin1String(kairn::rpc::methods::kRepoStatus)));
        QVERIFY(broker.calledMethods.contains(QLatin1String(kairn::rpc::methods::kSnapshotList)));
        QVERIFY(broker.calledMethods.contains(QLatin1String(kairn::rpc::methods::kContentStats)));
        live.lockRepository();
        QVERIFY(!broker.isConnected());
        QVERIFY(!live.unlocked());
    }

    void nasThreeStateSemantics() {
        // Healthy -> Mounted
        {
            Backend b(nullptr, nullptr, true, QStringLiteral("healthy"));
            LoadedWindow ui;
            QVERIFY(ui.load(&b));
            QCOMPARE(b.heroState(), QStringLiteral("protected"));
            QCOMPARE(b.nasMountState(), QStringLiteral("mounted"));
            QVERIFY(!b.hasDiagnosticIssue());
            auto *nasLbl = findItem(ui.window->contentItem(), QStringLiteral("nasStateLabel"));
            QVERIFY(nasLbl);
            QCOMPARE(nasLbl->property("text").toString(), QStringLiteral("Mounted"));
            QVERIFY2(ui.warnings.isEmpty(), qPrintable(ui.warnings.join('\n')));
        }

        // NAS Offline -> Calm, Protected, NOT failed/red!
        {
            Backend b(nullptr, nullptr, true, QStringLiteral("nas-offline"));
            LoadedWindow ui;
            QVERIFY(ui.load(&b));
            QCOMPARE(b.heroState(), QStringLiteral("protected"));
            QCOMPARE(b.nasMountState(), QStringLiteral("offline_safely"));
            QVERIFY(!b.hasDiagnosticIssue());
            auto *nasLbl = findItem(ui.window->contentItem(), QStringLiteral("nasStateLabel"));
            QVERIFY(nasLbl);
            QCOMPARE(nasLbl->property("text").toString(), QStringLiteral("Offline · Skipped Safely"));
            QVERIFY(nasLbl->property("color").value<QColor>() != ui.theme->colors().value(QStringLiteral("red")).value<QColor>());
            QVERIFY2(ui.warnings.isEmpty(), qPrintable(ui.warnings.join('\n')));
        }

        // NAS Path Missing -> Red error + failure diagnostic banner
        {
            Backend b(nullptr, nullptr, true, QStringLiteral("nas-missing"));
            LoadedWindow ui;
            QVERIFY(ui.load(&b));
            QCOMPARE(b.heroState(), QStringLiteral("failed"));
            QCOMPARE(b.nasMountState(), QStringLiteral("path_missing"));
            QVERIFY(b.hasDiagnosticIssue());
            QCOMPARE(b.diagnosticCategory(), QStringLiteral("missing_nas_subpath"));
            QCOMPARE(b.diagnosticOffendingPath(), QStringLiteral("/mnt/nas/Photos/Raw"));

            QTest::keyClick(ui.window, '5');
            auto *diagBanner = findItem(ui.window->contentItem(), QStringLiteral("failureDiagnosticsBanner"));
            QVERIFY(diagBanner);
            QTRY_VERIFY(diagBanner->isVisible());
            QVERIFY2(ui.warnings.isEmpty(), qPrintable(ui.warnings.join('\n')));
        }
    }

    void restoreWizardSafetyDefaultsAndOverwriteGate() {
        Backend backend(nullptr, nullptr, true, QStringLiteral("healthy"));
        LoadedWindow ui;
        QVERIFY(ui.load(&backend));

        // Open Snapshots view -> toggle Version History with V
        QTest::keyClick(ui.window, '2');
        QTest::keyClick(ui.window, 'V');
        QTRY_VERIFY(backend.versionDrawerOpen());

        // Open Safe Restore Wizard via Ctrl+Shift+R
        QTest::keyClick(ui.window, Qt::Key_R, Qt::ControlModifier | Qt::ShiftModifier);
        auto *dlg = ui.window->findChild<QObject *>(QStringLiteral("restoreWizardDialog"));
        QVERIFY(dlg);
        QTRY_VERIFY(dlg->property("opened").toBool());

        // 1. Non-destructive isolated default under ~/Restores/
        QVERIFY(!backend.restoreInPlace());
        QVERIFY(backend.restoreDestination().contains(QStringLiteral("/Restores/")));
        QVERIFY(backend.restoreAllowed());

        // 2. Switching to in-place defaults to skip-existing, overwrite OFF
        backend.setRestoreInPlace(true);
        QVERIFY(backend.restoreSkipExisting());
        QVERIFY(!backend.restoreOverwrite());
        QVERIFY(backend.restoreAllowed());

        // 3. Enabling overwrite forces atomic writes and BLOCKS until explicit checkbox confirmed
        backend.setRestoreOverwrite(true);
        QVERIFY(backend.restoreWriteAtomically());
        QVERIFY(!backend.restoreOverwriteConfirmed());
        QVERIFY(!backend.restoreAllowed());
        QVERIFY(!backend.restoreBlockingErrors().isEmpty());

        backend.setRestoreOverwriteConfirmed(true);
        QVERIFY(backend.restoreAllowed());

        // 4. Insufficient disk space pre-check blocks restore
        backend.setAvailableSpaceOverrideForTest(1024); // way smaller than estimated bytes
        QVERIFY(!backend.restoreSpaceSufficient());
        QVERIFY(!backend.restoreAllowed());

        // Restore space & execute cleanly
        backend.setAvailableSpaceOverrideForTest(500LL * 1024 * 1024 * 1024);
        QVERIFY(backend.restoreAllowed());
        backend.executeRestore();
        QVERIFY(backend.restoreCompleted());

        QTest::keyClick(ui.window, Qt::Key_Escape);
        QVERIFY2(ui.warnings.isEmpty(), qPrintable(ui.warnings.join('\n')));
    }

    void sourcesPickerEstimateAndUnsavedDiffBar() {
        FakeFilePicker picker;
        picker.nextDirectory = QStringLiteral("/home/alex/Music");
        Backend backend(nullptr, &picker, true, QStringLiteral("healthy"));
        LoadedWindow ui;
        QVERIFY(ui.load(&backend));

        QTest::keyClick(ui.window, '3');
        QVERIFY(!backend.hasUnsavedSourceChanges());

        // Trigger Add Folder via FakeFilePicker -> EstimateDialog opens automatically
        backend.requestAddSourceFolder();
        QCOMPARE(picker.openDirectoryCalls, 1);
        auto *estDlg = ui.window->findChild<QObject *>(QStringLiteral("estimateDialog"));
        QVERIFY(estDlg);
        QTRY_VERIFY(estDlg->property("opened").toBool());
        QCOMPARE(backend.estimatePath(), QStringLiteral("/home/alex/Music"));

        // Confirm add -> stages change & shows sticky unsaved diff bar
        backend.confirmEstimatedAdd();
        QMetaObject::invokeMethod(estDlg, "close");
        QVERIFY(backend.hasUnsavedSourceChanges());
        QVERIFY(backend.unsavedDiffPreview().contains(QStringLiteral("+   \"/home/alex/Music\"")));

        auto *diffBar = findItem(ui.window->contentItem(), QStringLiteral("unsavedSourceDiffBar"));
        QVERIFY(diffBar);
        QTRY_VERIFY(diffBar->isVisible());

        // Apply atomically clears staged state
        backend.applyStagedSourceChanges();
        QVERIFY(!backend.hasUnsavedSourceChanges());
        QTRY_VERIFY(!diffBar->isVisible());

        QVERIFY2(ui.warnings.isEmpty(), qPrintable(ui.warnings.join('\n')));
    }

    void policiesChartsAndCloudEgressGuard() {
        Backend backend(nullptr, nullptr, true, QStringLiteral("healthy"));
        LoadedWindow ui;
        QVERIFY(ui.load(&backend));

        QTest::keyClick(ui.window, '4');

        // Lowering retention triggers prune-risk warning
        QVERIFY(!backend.retentionPruneRisk());
        backend.setKeepDaily(3);
        QVERIFY(backend.retentionPruneRisk());

        // Ignore preset adds rules
        const int beforeRules = backend.ignoreRules().size();
        backend.applyIgnorePreset(QStringLiteral("build"));
        QVERIFY(backend.ignoreRules().size() > beforeRules);

        // Storage charts present and populated
        QVERIFY(!backend.funnelSeries().isEmpty());
        QVERIFY(!backend.sourceFootprintSeries().isEmpty());
        QVERIFY(!backend.trendSeries().isEmpty());

        auto *funnel = findItem(ui.window->contentItem(), QStringLiteral("funnelChart"));
        auto *sources = findItem(ui.window->contentItem(), QStringLiteral("sourcesChart"));
        auto *trend = findItem(ui.window->contentItem(), QStringLiteral("trendChart"));
        QVERIFY(funnel && sources && trend);

        // Verify Integrity defaults to 0% (zero cloud egress) and warns when > 0% on S3
        QCOMPARE(backend.verifyPercent(), 0);
        QVERIFY(backend.isCloudRepo());
        backend.setVerifyPercent(10);
        auto *egressWarn = findItem(ui.window->contentItem(), QStringLiteral("cloudEgressWarning"));
        QVERIFY(egressWarn);
        // Switch to Maintenance sub-tab so the warning becomes visible
        auto *maintTab = findItem(ui.window->contentItem(), QStringLiteral("policySubTab_3"));
        QVERIFY(maintTab);
        QMetaObject::invokeMethod(maintTab, "click");
        QTRY_VERIFY(egressWarn->isVisible());

        QVERIFY2(ui.warnings.isEmpty(), qPrintable(ui.warnings.join('\n')));
    }

    void shortcutSuppressionInTextFieldsAndHelpOverlay() {
        Backend backend(nullptr, nullptr, true, QStringLiteral("healthy"));
        LoadedWindow ui;
        QVERIFY(ui.load(&backend));

        // Go to Snapshots (page 1) and focus search TextField
        QTest::keyClick(ui.window, '2');
        auto *stack = findItem(ui.window->contentItem(), QStringLiteral("pageStack"));
        QVERIFY(stack);
        QTRY_COMPARE(stack->property("currentIndex").toInt(), 1);

        auto *search = findItem(ui.window->contentItem(), QStringLiteral("snapshotSearchField"));
        QVERIFY(search);
        search->forceActiveFocus();
        QTRY_VERIFY(search->hasActiveFocus());

        const bool unlockedBefore = backend.unlocked();
        // Pressing '1' or 'U' while typing MUST NOT switch view or toggle unlock!
        QTest::keyClick(ui.window, '1');
        QTest::keyClick(ui.window, 'U');
        QCOMPARE(stack->property("currentIndex").toInt(), 1);
        QCOMPARE(backend.unlocked(), unlockedBefore);

        // Escape clears input focus; then '?' opens ShortcutsOverlay and Escape closes it
        QTest::keyClick(ui.window, Qt::Key_Escape);
        QTRY_VERIFY(!search->hasActiveFocus());

        auto *help = ui.window->findChild<QObject *>(QStringLiteral("help"));
        QVERIFY(help);
        QTest::keyClick(ui.window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyClick(ui.window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(ui.warnings.isEmpty(), qPrintable(ui.warnings.join('\n')));
    }

    void runningJobLogsAndRedactedExport() {
        Backend backend(nullptr, nullptr, true, QStringLiteral("running"));
        LoadedWindow ui;
        QVERIFY(ui.load(&backend));

        QVERIFY(backend.jobActive());
        QTest::keyClick(ui.window, '5');
        auto *liveCard = findItem(ui.window->contentItem(), QStringLiteral("liveJobCard"));
        QVERIFY(liveCard);
        QTRY_VERIFY(liveCard->isVisible());

        // Export redacted diagnostics to temp file
        const QString exportPath = ui.tempDir.path() + "/diag.txt";
        QVERIFY(backend.exportDiagnosticsToFile(exportPath));
        QFile f(exportPath);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString content = QString::fromUtf8(f.readAll());
        QVERIFY(content.contains(QStringLiteral("Kairn Diagnostics Report (redacted)")));

        // Verify benign "0 errors" INFO lines are NOT misclassified as red errors
        kairn::LogLineModel logModel;
        logModel.setLogText(QStringLiteral(
            "03:15:01 INFO Starting backup\n"
            "03:15:02 WARN NAS offline — skipped safely\n"
            "03:20:50 INFO Snapshot creation completed with 0 errors (exit code 0)\n"
            "03:20:51 ERROR Backup finished with missing NAS source error (exit code 1)\n"));
        QCOMPARE(logModel.rowCount(), 4);
        QCOMPARE(logModel.data(logModel.index(0), kairn::LogLineModel::LevelRole).toString(), QStringLiteral("info"));
        QCOMPARE(logModel.data(logModel.index(1), kairn::LogLineModel::LevelRole).toString(), QStringLiteral("warning"));
        QCOMPARE(logModel.data(logModel.index(2), kairn::LogLineModel::LevelRole).toString(), QStringLiteral("info"));
        QCOMPARE(logModel.data(logModel.index(3), kairn::LogLineModel::LevelRole).toString(), QStringLiteral("error"));

        // Verify --subtab forwarding works cleanly
        Backend subTabBackend(nullptr, nullptr, true, QStringLiteral("healthy"), 3, {}, 2);
        QCOMPARE(subTabBackend.initialSubTab(), 2);

        backend.cancelActiveJob();
        QVERIFY(!backend.jobActive());
        QVERIFY2(ui.warnings.isEmpty(), qPrintable(ui.warnings.join('\n')));
    }

    void translationCatalogParityAndRtl() {
        auto loadCatalog = [](const QString &resPath) -> QJsonObject {
            QFile f(resPath);
            if (!f.open(QIODevice::ReadOnly))
                return {};
            return QJsonDocument::fromJson(f.readAll()).object();
        };

        const QJsonObject en = loadCatalog(QStringLiteral(":/i18n/en.json"));
        const QJsonObject da = loadCatalog(QStringLiteral(":/i18n/da.json"));
        const QJsonObject ar = loadCatalog(QStringLiteral(":/i18n/ar.json"));

        QVERIFY(!en.isEmpty());
        QCOMPARE(da.keys(), en.keys());
        QCOMPARE(ar.keys(), en.keys());

        for (const QString &k : en.keys()) {
            QVERIFY2(!da.value(k).toString().isEmpty(), qPrintable("Empty da key: " + k));
            QVERIFY2(!ar.value(k).toString().isEmpty(), qPrintable("Empty ar key: " + k));
        }

        // Verify Arabic RTL loads cleanly in QML with zero warnings
        Backend backend(nullptr, nullptr, true, QStringLiteral("healthy"));
        LoadedWindow rtlUi;
        QVERIFY(rtlUi.load(&backend, QStringLiteral("ar")));
        QVERIFY(rtlUi.translator->isRtl());
        QVERIFY2(rtlUi.warnings.isEmpty(), qPrintable(rtlUi.warnings.join('\n')));
    }

    void headlessCliCommands() {
        char arg0[] = "kairn";
        char arg1[] = "status";
        char *argv[] = {arg0, arg1};
        QVERIFY(kairn::shouldRunHeadless(2, argv));

        QString out;
        QCOMPARE(kairn::runCli({QStringLiteral("kairn"), QStringLiteral("--version")}, &out), 0);
        QVERIFY(out.contains(QStringLiteral("0.1.0")));

        out.clear();
        QCOMPARE(kairn::runCli({QStringLiteral("kairn"), QStringLiteral("--help")}, &out), 0);
        QVERIFY(out.contains(QStringLiteral("status")));

        out.clear();
        QCOMPARE(kairn::runCli({QStringLiteral("kairn"), QStringLiteral("status"), QStringLiteral("--json"), QStringLiteral("--demo")}, &out), 0);
        const auto statusDoc = QJsonDocument::fromJson(out.toUtf8());
        QVERIFY(statusDoc.isObject());
        QCOMPARE(statusDoc.object().value(QStringLiteral("heroState")).toString(), QStringLiteral("protected"));

        out.clear();
        QCOMPARE(kairn::runCli({QStringLiteral("kairn"), QStringLiteral("profiles"), QStringLiteral("--json"), QStringLiteral("--demo")}, &out), 0);
        const auto profDoc = QJsonDocument::fromJson(out.toUtf8());
        QVERIFY(profDoc.isObject());
        QVERIFY(profDoc.object().value(QStringLiteral("profiles")).toArray().size() >= 2);

        out.clear();
        QCOMPARE(kairn::runCli({QStringLiteral("kairn"), QStringLiteral("runs"), QStringLiteral("--json"), QStringLiteral("--demo")}, &out), 0);
        const auto runsDoc = QJsonDocument::fromJson(out.toUtf8());
        QVERIFY(runsDoc.isObject());
        QVERIFY(runsDoc.object().value(QStringLiteral("runs")).toArray().size() >= 5);
    }

    void filePreviewStatesAndNonOverlappingLayout() {
        // 1. Demo mode: image preview, text preview, binary fallback, and non-overlapping split layout
        {
            Backend backend(nullptr, nullptr, true, QStringLiteral("healthy"), 1);
            LoadedWindow ui;
            QVERIFY(ui.load(&backend));

            auto *browserPane = findItem(ui.window->contentItem(), QStringLiteral("fileBrowserPane"));
            auto *drawer = findItem(ui.window->contentItem(), QStringLiteral("versionDrawer"));
            auto *restoreBtn = findItem(ui.window->contentItem(), QStringLiteral("openRestoreButton"));
            auto *previewBtn = findItem(ui.window->contentItem(), QStringLiteral("previewButton"));
            QVERIFY(browserPane && drawer && restoreBtn && previewBtn);
            QVERIFY(!drawer->isVisible());

            // Open image preview in demo mode
            backend.previewEntry(QStringLiteral("Alpine-Sunrise-2026.png"), QStringLiteral("kobj105"), 1840000);
            QVERIFY(backend.previewOpen());
            QVERIFY(backend.previewIsImage());
            QVERIFY(backend.previewDataUri().startsWith(QStringLiteral("data:image/png;base64,")));
            QTRY_VERIFY(drawer->isVisible());

            auto *imgContainer = findItem(ui.window->contentItem(), QStringLiteral("previewImageContainer"));
            auto *previewImg = findItem(ui.window->contentItem(), QStringLiteral("previewImage"));
            QVERIFY(imgContainer && previewImg);
            QTRY_VERIFY(imgContainer->isVisible());
            QTRY_COMPARE(previewImg->property("status").toInt(), 1); // Image.Ready == 1
            QCOMPARE(previewImg->property("implicitWidth").toInt(), 480);
            QCOMPARE(previewImg->property("implicitHeight").toInt(), 320);

            // Verify strict non-overlapping split layout: browser pane ends before drawer starts,
            // and bottom action buttons fit completely inside browserPane!
            QTRY_VERIFY(browserPane->width() >= 250);
            QTRY_VERIFY(drawer->width() >= 260);
            const QPointF browserRight = browserPane->mapToScene(QPointF(browserPane->width(), 0));
            const QPointF drawerLeft = drawer->mapToScene(QPointF(0, 0));
            QVERIFY2(browserRight.x() <= drawerLeft.x() + 1.0,
                     qPrintable(QStringLiteral("Overlap detected: browserRight=%1 drawerLeft=%2")
                                    .arg(browserRight.x())
                                    .arg(drawerLeft.x())));
            const QPointF restoreRight = restoreBtn->mapToScene(QPointF(restoreBtn->width(), 0));
            QVERIFY2(restoreRight.x() <= browserRight.x() + 1.0,
                     qPrintable(QStringLiteral("Restore button overflows browser pane: %1 > %2")
                                    .arg(restoreRight.x())
                                    .arg(browserRight.x())));

            // Switch to text preview
            backend.previewEntry(QStringLiteral("Architecture-Notes.md"), QStringLiteral("kobj102"), 28400);
            auto *textContainer = findItem(ui.window->contentItem(), QStringLiteral("previewTextContainer"));
            auto *textArea = findItem(ui.window->contentItem(), QStringLiteral("previewTextArea"));
            QVERIFY(textContainer && textArea);
            QTRY_VERIFY(textContainer->isVisible());
            QVERIFY(!imgContainer->isVisible());
            QVERIFY(textArea->property("text").toString().contains(QStringLiteral("Architecture-Notes.md")));

            // Switch to binary fallback card (PDF)
            backend.previewEntry(QStringLiteral("Quarterly-Report-2026.pdf"), QStringLiteral("kobj101"), 4820000);
            auto *binCard = findItem(ui.window->contentItem(), QStringLiteral("previewBinaryCard"));
            auto *binRestoreBtn = findItem(ui.window->contentItem(), QStringLiteral("previewRestoreButton"));
            QVERIFY(binCard && binRestoreBtn);
            QTRY_VERIFY(binCard->isVisible());
            QVERIFY(binRestoreBtn->isVisible());
            QVERIFY(!textContainer->isVisible());
            QCOMPARE(backend.previewMimeType(), QStringLiteral("application/pdf"));

            QVERIFY2(ui.warnings.isEmpty(), qPrintable(ui.warnings.join('\n')));
        }

        // 2. Live broker async states: Loading -> Image -> Oversized -> Error
        {
            FakeBrokerClient broker;
            broker.deferPreview = true;
            FakeFilePicker picker;
            Backend live(&broker, &picker, false, QStringLiteral("healthy"), 1);
            live.unlockRepository();
            QVERIFY(live.unlocked());

            LoadedWindow ui;
            QVERIFY(ui.load(&live));

            auto *loadingState = findItem(ui.window->contentItem(), QStringLiteral("previewLoadingState"));
            auto *errorState = findItem(ui.window->contentItem(), QStringLiteral("previewErrorState"));
            auto *imgContainer = findItem(ui.window->contentItem(), QStringLiteral("previewImageContainer"));
            auto *binCard = findItem(ui.window->contentItem(), QStringLiteral("previewBinaryCard"));
            QVERIFY(loadingState && errorState && imgContainer && binCard);

            // Start async preview -> Loading state must be visible immediately
            live.previewEntry(QStringLiteral("sample-camera-photo.jpg"), QStringLiteral("kimg01"), 1740000);
            QVERIFY(live.previewLoading());
            QTRY_VERIFY(loadingState->isVisible());
            QVERIFY(!errorState->isVisible());
            QVERIFY(!imgContainer->isVisible());

            // Resolve with valid 1x1 PNG data URI -> Image state shown
            const QString tinyPngUri = QStringLiteral(
                "data:image/png;base64,"
                "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==");
            broker.resolvePendingPreview(kairn::RpcResponse::success(
                broker.pendingPreviewId,
                QJsonObject{
                    {"objectId", QStringLiteral("kimg01")},
                    {"size", 1740000},
                    {"sizeBytes", 68},
                    {"truncated", false},
                    {"tooLarge", false},
                    {"isImage", true},
                    {"isBinary", true},
                    {"mimeType", QStringLiteral("image/png")},
                    {"dataUri", tinyPngUri},
                    {"content", QString()},
                }));
            QVERIFY(!live.previewLoading());
            QTRY_VERIFY(imgContainer->isVisible());
            QVERIFY(!loadingState->isVisible());

            // Oversized image (>16MB) -> Binary/Too-Large info card shown
            live.previewEntry(QStringLiteral("huge-panorama.jpg"), QStringLiteral("kimg02"), 24000000);
            QVERIFY(live.previewLoading());
            broker.resolvePendingPreview(kairn::RpcResponse::success(
                broker.pendingPreviewId,
                QJsonObject{
                    {"objectId", QStringLiteral("kimg02")},
                    {"size", 24000000},
                    {"sizeBytes", 24000000},
                    {"truncated", true},
                    {"tooLarge", true},
                    {"isImage", true},
                    {"isBinary", true},
                    {"mimeType", QStringLiteral("image/jpeg")},
                    {"dataUri", QString()},
                    {"content", QString()},
                }));
            QVERIFY(live.previewTooLarge());
            QTRY_VERIFY(binCard->isVisible());
            QVERIFY(!imgContainer->isVisible());

            // Error state -> Red error banner with actual reason (never blank)
            live.previewEntry(QStringLiteral("corrupt.jpg"), QStringLiteral("kimg03"), 500000);
            QVERIFY(live.previewLoading());
            broker.resolvePendingPreview(kairn::RpcResponse::failure(
                broker.pendingPreviewId, kairn::rpc::kErrKopiaFailed,
                QStringLiteral("S3 object not found in repository")));
            QCOMPARE(live.previewError(), QStringLiteral("S3 object not found in repository"));
            QTRY_VERIFY(errorState->isVisible());
            QVERIFY(!loadingState->isVisible());
            QVERIFY(!binCard->isVisible());

            QVERIFY2(ui.warnings.isEmpty(), qPrintable(ui.warnings.join('\n')));
        }
    }
};

QTEST_MAIN(KairnUiTests)
#include "ui_tests.moc"
