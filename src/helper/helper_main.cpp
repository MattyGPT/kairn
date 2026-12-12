// kairn-helper — Core-only privileged/user JSON-RPC broker for Kairn.
// Strictly links ONLY kairn_engine (Qt6::Core/Network/DBus), zero GUI libraries.

#include "helper_server.h"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <csignal>
#include <sys/prctl.h>

int main(int argc, char *argv[]) {
    // Ensure immediate shutdown if the parent GUI crashes or exits unexpectedly.
    prctl(PR_SET_PDEATHSIG, SIGTERM);

    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("kairn-helper"));
    app.setApplicationVersion(QStringLiteral("0.1.0"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Kairn Kopia JSON-RPC helper"));
    parser.addHelpOption();
    parser.addVersionOption();

    const QCommandLineOption modeOpt(QStringLiteral("mode"), QStringLiteral("Execution mode: user or system"),
                                     QStringLiteral("mode"), QStringLiteral("user"));
    const QCommandLineOption configOpt(QStringLiteral("config"), QStringLiteral("Path to Kopia repository.config"),
                                       QStringLiteral("path"));
    parser.addOption(modeOpt);
    parser.addOption(configOpt);
    parser.process(app);

    const auto mode = parser.value(modeOpt) == QStringLiteral("system") ? kairn::HelperServer::Mode::System
                                                                        : kairn::HelperServer::Mode::User;
    const QString configPath = parser.value(configOpt);

    kairn::HelperServer server(mode, configPath);
    QObject::connect(&server, &kairn::HelperServer::shutdownRequested, &app, &QCoreApplication::quit);
    return server.runEventLoop();
}
