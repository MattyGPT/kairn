// kairn-helper — Core-only privileged/user JSON-RPC broker for Kairn.
// Strictly links ONLY kairn_engine (Qt6::Core/Network/DBus), zero GUI libraries.

#include "core/rpc_protocol.h"
#include "helper_server.h"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QSocketNotifier>
#include <QTextStream>
#include <csignal>
#include <fcntl.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <unistd.h>

namespace {

int g_sigPipe[2] = {-1, -1};

void posixSignalHandler(int sig) {
    if (g_sigPipe[0] >= 0) {
        const unsigned char b = static_cast<unsigned char>(sig & 0xff);
        const ssize_t ignored = ::write(g_sigPipe[0], &b, 1);
        (void)ignored;
    }
}

bool installSignalHandlers() {
    ::signal(SIGPIPE, SIG_IGN);

    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, g_sigPipe) != 0)
        return false;

    struct sigaction sa {};
    sa.sa_handler = posixSignalHandler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;

    ::sigaction(SIGTERM, &sa, nullptr);
    ::sigaction(SIGINT, &sa, nullptr);
    ::sigaction(SIGHUP, &sa, nullptr);
    return true;
}

} // namespace

int main(int argc, char *argv[]) {
    // Ensure immediate shutdown if the parent process dies unexpectedly.
    ::prctl(PR_SET_PDEATHSIG, SIGTERM);

    const bool sigOk = installSignalHandlers();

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

    const QString modeStr = parser.value(modeOpt);
    if (modeStr != QStringLiteral("user") && modeStr != QStringLiteral("system")) {
        QTextStream(stderr) << "kairn-helper: invalid --mode (expected 'user' or 'system')\n";
        return 2;
    }
    const auto mode = (modeStr == QStringLiteral("system")) ? kairn::HelperServer::Mode::System
                                                            : kairn::HelperServer::Mode::User;

    const QString configPath = parser.value(configOpt);
    if (!configPath.isEmpty() && !kairn::validate::isValidConfigPath(configPath)) {
        QTextStream(stderr) << "kairn-helper: invalid --config path\n";
        return 2;
    }

    kairn::HelperServer server(mode, configPath);
    QObject::connect(&server, &kairn::HelperServer::shutdownRequested, &app, &QCoreApplication::quit);

    QSocketNotifier *sigNotifier = nullptr;
    if (sigOk) {
        sigNotifier = new QSocketNotifier(g_sigPipe[1], QSocketNotifier::Read, &app);
        QObject::connect(sigNotifier, &QSocketNotifier::activated, &server, [&server]() {
            char buf[16];
            while (::read(g_sigPipe[1], buf, sizeof(buf)) > 0) {
            }
            server.requestGracefulShutdown();
        });
    }

    const int rc = server.runEventLoop();

    if (g_sigPipe[0] >= 0)
        ::close(g_sigPipe[0]);
    if (g_sigPipe[1] >= 0)
        ::close(g_sigPipe[1]);
    return rc;
}
