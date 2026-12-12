// kairn — Kopia Backup & Restore Manager for Omarchy and Linux.

#include <QCoreApplication>
#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>

#include "backend.h"
#include "broker_client.h"
#include "chart_item.h"
#include "cli.h"
#include "portalfilepicker.h"
#include "theme.h"
#include "translator.h"

namespace {

QString parseFlagValue(const QStringList &args, const QString &flag) {
    for (int i = 1; i < args.size(); ++i) {
        if (args[i].startsWith(flag + QLatin1Char('=')))
            return args[i].mid(flag.size() + 1);
        if (args[i] == flag && i + 1 < args.size())
            return args[i + 1];
    }
    return {};
}

} // namespace

int main(int argc, char *argv[]) {
    if (kairn::shouldRunHeadless(argc, argv)) {
        QCoreApplication app(argc, argv);
        app.setApplicationName(QStringLiteral("kairn"));
        app.setApplicationVersion(QStringLiteral("0.1.0"));
        return kairn::runCli(app.arguments());
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("kairn"));
    app.setApplicationVersion(QStringLiteral("0.1.0"));

    // Matches the window to kairn.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon. The compiled-in copy covers
    // a run from build/, and needs qt6-svg's icon engine.
    app.setDesktopFileName(QStringLiteral("kairn"));
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("kairn"), QIcon(QStringLiteral(":/kairn.svg"))));

    QQuickStyle::setStyle(QStringLiteral("Material"));
    qmlRegisterType<kairn::StorageChartItem>("Kairn", 1, 0, "StorageChartItem");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    kairn::ProcessBrokerClient broker;
    PortalFilePicker filePicker;

    const QStringList args = app.arguments();
    const bool demoMode = args.contains(QStringLiteral("--demo"));
    const QString demoState = parseFlagValue(args, QStringLiteral("--demo-state"));
    const QString pageStr = parseFlagValue(args, QStringLiteral("--page"));
    const int initialPage = pageStr.isEmpty() ? 0 : pageStr.toInt();
    const QString subTabStr = parseFlagValue(args, QStringLiteral("--subtab"));
    const int initialSubTab = subTabStr.isEmpty() ? 0 : subTabStr.toInt();
    const QString initialDialog = parseFlagValue(args, QStringLiteral("--dialog"));

    Backend backend(demoMode ? nullptr : &broker, &filePicker, demoMode,
                    demoState.isEmpty() ? QStringLiteral("healthy") : demoState,
                    initialPage, initialDialog, initialSubTab);

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty(QStringLiteral("translator"), &translator);
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
    engine.load(QUrl(QStringLiteral("qrc:/Main.qml")));
    if (engine.rootObjects().isEmpty())
        return 1;

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display: size it to OMARCHY_LOOK_SIZE when given,
    // press the keys in OMARCHY_LOOK_KEYS through the window's Shortcuts,
    // save it once it has settled, and quit.
    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
                        && shortcut->property("enabled").toBool()
                        && QKeySequence(shortcut->property("sequence").toString()) == key) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS")
                              ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS")
                              : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
