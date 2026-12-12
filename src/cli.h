#pragma once

// Headless CLI handler for Kairn (status --json, profiles --json, runs --json,
// --help, --version). Owned by ui-worker in Stage 2B.

#include <QStringList>

namespace kairn {

// Inspects raw argv BEFORE QGuiApplication construction so headless commands
// set QT_QPA_PLATFORM=offscreen and work with no display.
bool shouldRunHeadless(int argc, char *argv[]);

// Executes the CLI command and returns a process exit code (0 or 1).
int runCli(const QStringList &arguments);

} // namespace kairn
