#include "wrapper_config.h"

#include "rpc_protocol.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>

namespace kairn {

namespace {

struct ArraySpan {
    bool found = false;
    bool valid = false;
    qsizetype bodyStart = -1; // character index right after '('
    qsizetype bodyEnd = -1;   // character index of matching ')'
    QStringList items;
    QString error;
};

QString unquoteScalar(const QString &raw) {
    QString s = raw.trimmed();
    if (s.size() >= 2 && s.front() == QLatin1Char('"') && s.back() == QLatin1Char('"')) {
        s = s.mid(1, s.size() - 2);
        QString out;
        out.reserve(s.size());
        for (qsizetype i = 0; i < s.size(); ++i) {
            if (s[i] == QLatin1Char('\\') && i + 1 < s.size()) {
                const QChar next = s[i + 1];
                if (next == QLatin1Char('"') || next == QLatin1Char('\\') || next == QLatin1Char('$')
                    || next == QLatin1Char('`')) {
                    out.append(next);
                    ++i;
                    continue;
                }
            }
            out.append(s[i]);
        }
        return out;
    }
    if (s.size() >= 2 && s.front() == QLatin1Char('\'') && s.back() == QLatin1Char('\''))
        return s.mid(1, s.size() - 2);
    return s;
}

QString extractScalarVar(const QString &content, const QString &varName) {
    // Matches line-leading `VARNAME=value` (with optional trailing comment when unquoted).
    const QRegularExpression re(QStringLiteral(R"(^[ \t]*%1=([^\r\n]+))").arg(QRegularExpression::escape(varName)),
                                QRegularExpression::MultilineOption);
    const QRegularExpressionMatch m = re.match(content);
    if (!m.hasMatch())
        return {};

    QString rhs = m.captured(1).trimmed();
    // Strip inline comments outside quotes.
    bool inSingle = false;
    bool inDouble = false;
    for (qsizetype i = 0; i < rhs.size(); ++i) {
        const QChar c = rhs[i];
        if (c == QLatin1Char('\\') && inDouble && i + 1 < rhs.size()) {
            ++i;
            continue;
        }
        if (c == QLatin1Char('\'') && !inDouble)
            inSingle = !inSingle;
        else if (c == QLatin1Char('"') && !inSingle)
            inDouble = !inDouble;
        else if (c == QLatin1Char('#') && !inSingle && !inDouble) {
            rhs = rhs.left(i).trimmed();
            break;
        }
    }
    return unquoteScalar(rhs);
}

// Finds `VARNAME=( ... )` at line start and parses its literal elements.
ArraySpan findArraySpan(const QString &content, const QString &varName) {
    ArraySpan span;
    const QRegularExpression re(QStringLiteral(R"(^[ \t]*%1=\()").arg(QRegularExpression::escape(varName)),
                                QRegularExpression::MultilineOption);
    const QRegularExpressionMatch m = re.match(content);
    if (!m.hasMatch())
        return span;

    // Ensure there isn't a second duplicate assignment of the same array variable.
    if (re.match(content, m.capturedEnd()).hasMatch()) {
        span.found = true;
        span.valid = false;
        span.error = QStringLiteral("Multiple %1=(...) definitions found; script marked read-only.").arg(varName);
        return span;
    }

    span.found = true;
    span.bodyStart = m.capturedEnd();

    qsizetype i = span.bodyStart;
    const qsizetype n = content.size();
    bool closed = false;

    while (i < n) {
        // Skip whitespace.
        while (i < n && content[i].isSpace())
            ++i;
        if (i >= n)
            break;

        // Skip comment lines inside array literal.
        if (content[i] == QLatin1Char('#')) {
            while (i < n && content[i] != QLatin1Char('\n'))
                ++i;
            continue;
        }

        if (content[i] == QLatin1Char(')')) {
            span.bodyEnd = i;
            closed = true;
            break;
        }

        // Parse one bash word token (may concatenate quoted and unquoted segments).
        QString token;
        while (i < n && !content[i].isSpace() && content[i] != QLatin1Char(')') && content[i] != QLatin1Char('#')) {
            const QChar c = content[i];
            if (c == QLatin1Char('\'')) {
                ++i;
                bool quoteClosed = false;
                while (i < n) {
                    if (content[i] == QLatin1Char('\'')) {
                        ++i;
                        quoteClosed = true;
                        break;
                    }
                    token.append(content[i++]);
                }
                if (!quoteClosed) {
                    span.valid = false;
                    span.error = QStringLiteral("Unclosed single quote in %1.").arg(varName);
                    return span;
                }
            } else if (c == QLatin1Char('"')) {
                ++i;
                bool quoteClosed = false;
                while (i < n) {
                    if (content[i] == QLatin1Char('\\') && i + 1 < n) {
                        const QChar next = content[i + 1];
                        if (next == QLatin1Char('"') || next == QLatin1Char('\\') || next == QLatin1Char('$')
                            || next == QLatin1Char('`')) {
                            token.append(next);
                            i += 2;
                            continue;
                        }
                    }
                    if (content[i] == QLatin1Char('`')
                        || (content[i] == QLatin1Char('$') && i + 1 < n && content[i + 1] == QLatin1Char('('))) {
                        span.valid = false;
                        span.error = QStringLiteral("Dynamic command substitution inside %1 is not editable.")
                                         .arg(varName);
                        return span;
                    }
                    if (content[i] == QLatin1Char('"')) {
                        ++i;
                        quoteClosed = true;
                        break;
                    }
                    token.append(content[i++]);
                }
                if (!quoteClosed) {
                    span.valid = false;
                    span.error = QStringLiteral("Unclosed double quote in %1.").arg(varName);
                    return span;
                }
            } else if (c == QLatin1Char('\\') && i + 1 < n) {
                ++i;
                token.append(content[i++]);
            } else if (c == QLatin1Char('`')
                       || (c == QLatin1Char('$') && i + 1 < n && content[i + 1] == QLatin1Char('('))) {
                span.valid = false;
                span.error = QStringLiteral("Dynamic command substitution inside %1 is not editable.").arg(varName);
                return span;
            } else {
                token.append(content[i++]);
            }
        }

        if (!token.isEmpty())
            span.items.append(token);
    }

    if (!closed) {
        span.valid = false;
        span.error = QStringLiteral("Unclosed array literal %1=(.").arg(varName);
        return span;
    }

    span.valid = true;
    return span;
}

QString formatArrayBody(const QStringList &paths) {
    if (paths.isEmpty())
        return QStringLiteral("\n");
    QString out = QStringLiteral("\n");
    for (const QString &p : paths) {
        // Every path has already passed isSafeWrapperPath (no ", \, $, `, control chars).
        out += QStringLiteral("  \"") + p + QStringLiteral("\"\n");
    }
    return out;
}

QString stripArrayBodies(const QString &content) {
    const ArraySpan local = findArraySpan(content, QStringLiteral("LOCAL_PATHS"));
    const ArraySpan syn = findArraySpan(content, QStringLiteral("SYNOLOGY_PATHS"));

    struct Span {
        qsizetype start;
        qsizetype end;
    };
    QList<Span> spans;
    if (local.found && local.valid)
        spans.append({local.bodyStart, local.bodyEnd});
    if (syn.found && syn.valid)
        spans.append({syn.bodyStart, syn.bodyEnd});

    // Replace from back to front so indices stay valid.
    std::sort(spans.begin(), spans.end(), [](const Span &a, const Span &b) { return a.start > b.start; });
    QString stripped = content;
    for (const Span &s : spans)
        stripped.replace(s.start, s.end - s.start, QStringLiteral("<ARRAY_BODY>"));
    return stripped;
}

} // namespace

bool WrapperConfigEditor::isSafeWrapperPath(const QString &path, QString *error) {
    if (!validate::isValidAbsolutePath(path)) {
        if (error)
            *error = QStringLiteral("Invalid path '%1': must be an absolute path without '..' or control characters.")
                         .arg(path);
        return false;
    }

    // Reject shell metacharacters / command-injection / quote-breaking characters.
    static const QString forbidden = QStringLiteral("\"`$\\;|&<>");
    for (const QChar ch : path) {
        if (forbidden.contains(ch)) {
            if (error)
                *error = QStringLiteral("Path '%1' contains forbidden shell character '%2'.").arg(path, ch);
            return false;
        }
    }
    return true;
}

WrapperConfig WrapperConfigEditor::parseFile(const QString &path) {
    WrapperConfig cfg;
    cfg.filePath = path;

    QFile f(path);
    if (!f.exists()) {
        cfg.parseError = QStringLiteral("Wrapper script does not exist: ") + path;
        return cfg;
    }
    if (!f.open(QIODevice::ReadOnly)) {
        cfg.parseError = QStringLiteral("Cannot read wrapper script '%1': %2").arg(path, f.errorString());
        return cfg;
    }
    return parseContent(QString::fromUtf8(f.readAll()), path);
}

WrapperConfig WrapperConfigEditor::parseContent(const QString &content, const QString &filePath) {
    WrapperConfig cfg;
    cfg.filePath = filePath;

    if (content.trimmed().isEmpty()) {
        cfg.parseError = QStringLiteral("Wrapper script is empty.");
        return cfg;
    }

    cfg.configPath = extractScalarVar(content, QStringLiteral("CONFIG"));
    cfg.synologyHost = extractScalarVar(content, QStringLiteral("SYNOLOGY_HOST"));
    cfg.synologyMount = extractScalarVar(content, QStringLiteral("SYNOLOGY_MOUNT"));
    cfg.synologySource = extractScalarVar(content, QStringLiteral("SYNOLOGY_SOURCE"));

    // Resolve ${SYNOLOGY_HOST} / $SYNOLOGY_HOST reference inside SYNOLOGY_SOURCE.
    if (!cfg.synologyHost.isEmpty() && !cfg.synologySource.isEmpty()) {
        cfg.synologySource.replace(QStringLiteral("${SYNOLOGY_HOST}"), cfg.synologyHost);
        cfg.synologySource.replace(QStringLiteral("$SYNOLOGY_HOST"), cfg.synologyHost);
    }

    const ArraySpan localSpan = findArraySpan(content, QStringLiteral("LOCAL_PATHS"));
    const ArraySpan synSpan = findArraySpan(content, QStringLiteral("SYNOLOGY_PATHS"));

    if (!localSpan.found) {
        cfg.valid = false;
        cfg.editable = false;
        cfg.parseError = QStringLiteral("Unrecognized custom script (missing LOCAL_PATHS array); read-only.");
        return cfg;
    }

    if (!localSpan.valid) {
        cfg.valid = false;
        cfg.editable = false;
        cfg.parseError = localSpan.error;
        return cfg;
    }

    if (synSpan.found && !synSpan.valid) {
        cfg.valid = false;
        cfg.editable = false;
        cfg.parseError = synSpan.error;
        return cfg;
    }

    // Require recognizable kopia wrapper structure (CONFIG= and kopia invocation).
    const bool invokesKopia = content.contains(QStringLiteral("kopia snapshot create"))
        || content.contains(QStringLiteral("/kopia "));
    if (cfg.configPath.isEmpty() || !invokesKopia) {
        cfg.valid = false;
        cfg.editable = false;
        cfg.parseError = QStringLiteral("Unrecognized custom backup script (missing CONFIG or kopia command); read-only.");
        return cfg;
    }

    cfg.localPaths = localSpan.items;
    if (synSpan.found)
        cfg.synologyPaths = synSpan.items;

    cfg.valid = true;
    cfg.editable = true;
    return cfg;
}

QString WrapperConfigEditor::rewriteArrays(const QString &originalContent, const QStringList &localPaths,
                                           const QStringList &synologyPaths, QString *error) {
    const WrapperConfig parsed = parseContent(originalContent);
    if (!parsed.editable) {
        if (error)
            *error = parsed.parseError.isEmpty() ? QStringLiteral("Script is not editable.") : parsed.parseError;
        return {};
    }

    for (const QString &p : localPaths) {
        if (!isSafeWrapperPath(p, error))
            return {};
    }
    for (const QString &p : synologyPaths) {
        if (!isSafeWrapperPath(p, error))
            return {};
    }

    const ArraySpan localSpan = findArraySpan(originalContent, QStringLiteral("LOCAL_PATHS"));
    const ArraySpan synSpan = findArraySpan(originalContent, QStringLiteral("SYNOLOGY_PATHS"));

    if (!localSpan.found || !localSpan.valid) {
        if (error)
            *error = QStringLiteral("LOCAL_PATHS array not found.");
        return {};
    }
    if (!synSpan.found && !synologyPaths.isEmpty()) {
        if (error)
            *error = QStringLiteral("Script does not define SYNOLOGY_PATHS array; cannot add NAS paths.");
        return {};
    }

    struct Replacement {
        qsizetype start;
        qsizetype end;
        QString body;
    };
    QList<Replacement> reps;
    reps.append({localSpan.bodyStart, localSpan.bodyEnd, formatArrayBody(localPaths)});
    if (synSpan.found)
        reps.append({synSpan.bodyStart, synSpan.bodyEnd, formatArrayBody(synologyPaths)});

    // Apply replacements back-to-front so earlier offsets stay exact.
    std::sort(reps.begin(), reps.end(), [](const Replacement &a, const Replacement &b) { return a.start > b.start; });

    QString updated = originalContent;
    for (const Replacement &r : reps)
        updated.replace(r.start, r.end - r.start, r.body);

    // Hard invariant: every single byte outside LOCAL_PATHS/SYNOLOGY_PATHS bodies MUST be identical.
    if (stripArrayBodies(originalContent) != stripArrayBodies(updated)) {
        if (error)
            *error = QStringLiteral("Internal safety check failed: non-array script content would have changed.");
        return {};
    }

    return updated;
}

QString WrapperConfigEditor::diffPreview(const QString &originalContent, const QString &updatedContent) {
    if (originalContent == updatedContent)
        return {};

    const QStringList oldLines = originalContent.split(QLatin1Char('\n'));
    const QStringList newLines = updatedContent.split(QLatin1Char('\n'));

    // Find common prefix and suffix for a concise unified-style preview.
    qsizetype prefix = 0;
    const qsizetype minLen = qMin(oldLines.size(), newLines.size());
    while (prefix < minLen && oldLines[prefix] == newLines[prefix])
        ++prefix;

    qsizetype oldEnd = oldLines.size();
    qsizetype newEnd = newLines.size();
    while (oldEnd > prefix && newEnd > prefix && oldLines[oldEnd - 1] == newLines[newEnd - 1]) {
        --oldEnd;
        --newEnd;
    }

    const qsizetype ctxStart = qMax<qsizetype>(0, prefix - 2);
    const qsizetype ctxOldEnd = qMin<qsizetype>(oldLines.size(), oldEnd + 2);
    const qsizetype ctxNewEnd = qMin<qsizetype>(newLines.size(), newEnd + 2);

    QString out;
    out += QStringLiteral("--- original\n+++ updated\n");
    out += QStringLiteral("@@ -%1,%2 +%3,%4 @@\n")
               .arg(ctxStart + 1)
               .arg(ctxOldEnd - ctxStart)
               .arg(ctxStart + 1)
               .arg(ctxNewEnd - ctxStart);

    for (qsizetype i = ctxStart; i < prefix; ++i)
        out += QStringLiteral(" ") + oldLines[i] + QLatin1Char('\n');
    for (qsizetype i = prefix; i < oldEnd; ++i)
        out += QStringLiteral("-") + oldLines[i] + QLatin1Char('\n');
    for (qsizetype i = prefix; i < newEnd; ++i)
        out += QStringLiteral("+") + newLines[i] + QLatin1Char('\n');
    for (qsizetype i = oldEnd; i < ctxOldEnd; ++i)
        out += QStringLiteral(" ") + oldLines[i] + QLatin1Char('\n');

    return out;
}

bool WrapperConfigEditor::validateShellSyntax(const QString &scriptContent, QString *error) {
    QProcess proc;
    proc.start(QStringLiteral("/usr/bin/bash"), {QStringLiteral("-n")});
    if (!proc.waitForStarted(3000)) {
        if (error)
            *error = QStringLiteral("Failed to start /usr/bin/bash -n: ") + proc.errorString();
        return false;
    }
    proc.write(scriptContent.toUtf8());
    proc.closeWriteChannel();
    if (!proc.waitForFinished(5000)) {
        proc.kill();
        proc.waitForFinished(500);
        if (error)
            *error = QStringLiteral("Timed out running /usr/bin/bash -n.");
        return false;
    }
    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        if (error)
            *error = QStringLiteral("Shell syntax validation failed: ")
                + QString::fromUtf8(proc.readAllStandardError()).trimmed();
        return false;
    }
    return true;
}

bool WrapperConfigEditor::applyAtomically(const QString &scriptPath, const QStringList &localPaths,
                                          const QStringList &synologyPaths, const QString &backupDir, QString *error) {
    if (!validate::isValidAbsolutePath(scriptPath)) {
        if (error)
            *error = QStringLiteral("Invalid script path: ") + scriptPath;
        return false;
    }

    QFile origFile(scriptPath);
    if (!origFile.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("Cannot open wrapper script '%1': %2").arg(scriptPath, origFile.errorString());
        return false;
    }
    const QByteArray originalBytes = origFile.readAll();
    const QFileDevice::Permissions origPerms = origFile.permissions();
    origFile.close();

    const QString originalContent = QString::fromUtf8(originalBytes);
    const QString updatedContent = rewriteArrays(originalContent, localPaths, synologyPaths, error);
    if (updatedContent.isEmpty())
        return false;

    if (!validateShellSyntax(updatedContent, error))
        return false;

    // 1. Archive timestamped backup before touching scriptPath.
    const QString resolvedBackupDir =
        backupDir.isEmpty() ? (QFileInfo(scriptPath).absolutePath()) : backupDir;
    if (!QDir().mkpath(resolvedBackupDir)) {
        if (error)
            *error = QStringLiteral("Failed to create backup directory: ") + resolvedBackupDir;
        return false;
    }

    const QString stamp = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
    const QString backupPath =
        resolvedBackupDir + QLatin1Char('/') + QFileInfo(scriptPath).fileName() + QLatin1Char('.') + stamp
        + QStringLiteral(".bak");

    {
        QSaveFile bak(backupPath);
        bak.setDirectWriteFallback(false);
        if (!bak.open(QIODevice::WriteOnly) || bak.write(originalBytes) != originalBytes.size() || !bak.commit()) {
            if (error)
                *error = QStringLiteral("Failed to write backup file '%1': %2").arg(backupPath, bak.errorString());
            return false;
        }
    }

    auto rollback = [&] {
        QSaveFile rb(scriptPath);
        rb.setDirectWriteFallback(false);
        if (rb.open(QIODevice::WriteOnly) && rb.write(originalBytes) == originalBytes.size() && rb.commit()) {
            QFile::setPermissions(scriptPath, origPerms);
        }
    };

    // 2. Atomically write updated script via QSaveFile (no direct write fallback).
    const QByteArray updatedBytes = updatedContent.toUtf8();
    const QFileDevice::Permissions desiredPerms = origPerms != QFileDevice::Permissions{}
        ? origPerms
        : (QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner | QFileDevice::ReadGroup
           | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::ExeOther);

    {
        QSaveFile out(scriptPath);
        out.setDirectWriteFallback(false);
        if (!out.open(QIODevice::WriteOnly)) {
            if (error)
                *error = QStringLiteral("Failed to open atomic save file for '%1': %2")
                             .arg(scriptPath, out.errorString());
            return false;
        }
        if (out.write(updatedBytes) != updatedBytes.size()) {
            out.cancelWriting();
            if (error)
                *error = QStringLiteral("Short write while updating '%1': %2").arg(scriptPath, out.errorString());
            return false;
        }
        out.setPermissions(desiredPerms);
        if (!out.commit()) {
            if (error)
                *error = QStringLiteral("Failed to atomically commit '%1': %2").arg(scriptPath, out.errorString());
            return false;
        }
    }

    // Ensure 0755 / original permissions survived atomic rename across filesystems/umasks.
    if (!QFile::setPermissions(scriptPath, desiredPerms)) {
        rollback();
        if (error)
            *error = QStringLiteral("Failed to restore permissions on '%1'; rolled back.").arg(scriptPath);
        return false;
    }

    // 3. Re-read and verify on-disk syntax; rollback on any mismatch.
    QFile verifyFile(scriptPath);
    if (!verifyFile.open(QIODevice::ReadOnly)) {
        rollback();
        if (error)
            *error = QStringLiteral("Post-write verification failed to read '%1'; rolled back.").arg(scriptPath);
        return false;
    }
    const QString onDisk = QString::fromUtf8(verifyFile.readAll());
    verifyFile.close();

    QString verifyErr;
    if (onDisk != updatedContent || !validateShellSyntax(onDisk, &verifyErr)) {
        rollback();
        if (error)
            *error = QStringLiteral("Post-write verification failed (%1); rolled back.").arg(verifyErr);
        return false;
    }

    return true;
}

} // namespace kairn
