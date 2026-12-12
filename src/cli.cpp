#include "cli.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>

namespace kairn {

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

int runCli(const QStringList &arguments) {
    QTextStream out(stdout);
    if (arguments.contains(QStringLiteral("--version")) || arguments.contains(QStringLiteral("-v"))) {
        out << QCoreApplication::applicationName() << " " << QCoreApplication::applicationVersion() << "\n";
        return 0;
    }
    if (arguments.contains(QStringLiteral("--help")) || arguments.contains(QStringLiteral("-h"))) {
        out << "Usage: kairn [open | status [--json] | profiles [--json] | runs [--json]] [--demo]\n";
        return 0;
    }
    if (arguments.contains(QStringLiteral("--json"))) {
        const QJsonObject obj{{"app", "kairn"}, {"version", QCoreApplication::applicationVersion()}, {"ok", true}};
        out << QJsonDocument(obj).toJson(QJsonDocument::Compact) << "\n";
        return 0;
    }
    out << "Kairn " << QCoreApplication::applicationVersion() << "\n";
    return 0;
}

} // namespace kairn
