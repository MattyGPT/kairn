#pragma once

// Headless CLI handler for Kairn (status --json, profiles --json, runs --json,
// --help, --version). Works via QCoreApplication with zero display server.

#include <QString>
#include <QStringList>

namespace kairn {

// Inspects raw argv BEFORE QGuiApplication construction so headless commands
// run purely via QCoreApplication with no display required.
bool shouldRunHeadless(int argc, char *argv[]);

// Executes the CLI command and writes to `output` (or stdout if null).
// Returns process exit code (0 on success, 1 on error).
int runCli(const QStringList &arguments, QString *capturedOutput = nullptr);

} // namespace kairn
