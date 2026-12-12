#pragma once

// Parser and safe atomic span-editor for /usr/local/bin/kopia-backup wrapper scripts.
// Core-only (no GUI dependencies). Owned by engine-worker in Stage 2B.

#include "types.h"

#include <QString>
#include <QStringList>

namespace kairn {

class WrapperConfigEditor {
public:
    static WrapperConfig parseFile(const QString &path);
    static WrapperConfig parseContent(const QString &content, const QString &filePath = {});

    // Replaces ONLY LOCAL_PATHS=(...) and SYNOLOGY_PATHS=(...), preserving every
    // other byte of the script. Rejects control characters or invalid paths.
    static QString rewriteArrays(const QString &originalContent, const QStringList &localPaths,
                                 const QStringList &synologyPaths, QString *error = nullptr);

    // Additive alias matching design doc naming.
    static QString renderUpdatedScript(const QString &originalContent, const QStringList &localPaths,
                                       const QStringList &synologyPaths, QString *error = nullptr) {
        return rewriteArrays(originalContent, localPaths, synologyPaths, error);
    }

    // Produces a unified-style diff preview between original and updated content.
    static QString diffPreview(const QString &originalContent, const QString &updatedContent);

    // Validates script syntax with `/usr/bin/bash -n`.
    static bool validateShellSyntax(const QString &scriptContent, QString *error = nullptr);

    // Archives a timestamped .bak in backupDir, validates bash -n and non-array
    // byte invariance, and atomically replaces scriptPath preserving permissions.
    static bool applyAtomically(const QString &scriptPath, const QStringList &localPaths,
                                const QStringList &synologyPaths, const QString &backupDir,
                                QString *error = nullptr);

    // Validates a single path for safe inclusion in a bash array literal.
    static bool isSafeWrapperPath(const QString &path, QString *error = nullptr);
};

} // namespace kairn
