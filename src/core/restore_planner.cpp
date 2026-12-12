#include "restore_planner.h"

#include "rpc_protocol.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStorageInfo>

namespace kairn {

namespace {

QString sanitizeFolderComponent(const QString &sourcePath) {
    QString cleaned = QDir::cleanPath(sourcePath.trimmed());
    while (cleaned.size() > 1 && cleaned.endsWith(QLatin1Char('/')))
        cleaned.chop(1);

    QString base;
    if (cleaned.isEmpty() || cleaned == QStringLiteral("/")) {
        base = QStringLiteral("root");
    } else {
        base = QFileInfo(cleaned).fileName();
        if (base.isEmpty())
            base = QStringLiteral("snapshot");
    }

    QString out;
    out.reserve(base.size());
    bool prevDash = false;
    for (const QChar ch : base) {
        if (ch.isLetterOrNumber() || ch == QLatin1Char('_') || ch == QLatin1Char('.')) {
            out.append(ch);
            prevDash = false;
        } else if (!prevDash && !out.isEmpty()) {
            out.append(QLatin1Char('-'));
            prevDash = true;
        }
    }
    while (out.startsWith(QLatin1Char('.')) || out.startsWith(QLatin1Char('-')))
        out.remove(0, 1);
    while (out.endsWith(QLatin1Char('-')))
        out.chop(1);

    if (out.isEmpty())
        out = QStringLiteral("snapshot");
    return out;
}

qint64 queryAvailableDiskBytes(const QString &targetPath) {
    QString probe = QDir::cleanPath(targetPath);
    while (!probe.isEmpty() && !QFileInfo::exists(probe)) {
        const QString parent = QFileInfo(probe).path();
        if (parent == probe)
            break;
        probe = parent;
    }
    if (probe.isEmpty())
        return -1;
    const QStorageInfo info(probe);
    if (!info.isValid() || !info.isReady())
        return -1;
    return info.bytesAvailable();
}

bool isValidRelativeSubpath(const QString &subpath) {
    if (subpath.isEmpty())
        return true;
    if (subpath.size() > 4096 || validate::hasControlChars(subpath))
        return false;
    const QStringList segments = subpath.split(QLatin1Char('/'));
    for (const QString &seg : segments) {
        if (seg == QStringLiteral("..") || seg == QStringLiteral("."))
            return false;
    }
    return true;
}

} // namespace

QString RestorePlanner::defaultRestoreDestination(const QString &sourcePath, const QDateTime &now,
                                                  const QString &baseDir) {
    const QString rootDir =
        baseDir.trimmed().isEmpty() ? (QDir::homePath() + QStringLiteral("/Restores")) : QDir::cleanPath(baseDir);
    const QString safeName = sanitizeFolderComponent(sourcePath);
    const QDateTime ts = now.isValid() ? now : QDateTime::currentDateTime();
    const QString stamp = ts.toString(QStringLiteral("yyyy-MM-dd_HHmm"));

    const QString baseCandidate = rootDir + QLatin1Char('/') + safeName + QLatin1Char('-') + stamp;
    if (!QFileInfo::exists(baseCandidate))
        return baseCandidate;

    for (int suffix = 2; suffix < 10000; ++suffix) {
        const QString candidate = baseCandidate + QLatin1Char('-') + QString::number(suffix);
        if (!QFileInfo::exists(candidate))
            return candidate;
    }
    return baseCandidate + QLatin1Char('-') + QString::number(QDateTime::currentMSecsSinceEpoch());
}

RestorePlan RestorePlanner::buildPlan(const RestoreOptions &options, qint64 availableBytes, bool runningAsRoot) {
    RestorePlan plan;

    // 1. Validate objectId & optional subpath (blocks flag injection, control chars, traversal).
    const QString objId = options.objectId.trimmed();
    if (!validate::isValidObjectId(objId)) {
        plan.blockingErrors.append(
            QStringLiteral("Invalid snapshot object ID '%1' (must not start with '-' or contain '..' or control chars).")
                .arg(options.objectId));
    }

    QString targetObject = objId;
    if (!options.subpath.isEmpty()) {
        if (!isValidRelativeSubpath(options.subpath)) {
            plan.blockingErrors.append(
                QStringLiteral("Invalid restore subpath '%1' (traversal or control characters rejected).")
                    .arg(options.subpath));
        } else {
            QString rel = options.subpath;
            while (rel.startsWith(QLatin1Char('/')))
                rel.remove(0, 1);
            while (rel.endsWith(QLatin1Char('/')))
                rel.chop(1);
            if (!rel.isEmpty()) {
                targetObject = objId + QLatin1Char('/') + rel;
                if (!validate::isValidObjectId(targetObject)) {
                    plan.blockingErrors.append(QStringLiteral("Combined restore object path '%1' is invalid.")
                                                   .arg(targetObject));
                }
            }
        }
    }

    // 2. Resolve and validate destination path.
    QString rawDest;
    if (options.inPlace) {
        rawDest = !options.destinationPath.trimmed().isEmpty() ? options.destinationPath.trimmed()
                                                               : options.sourcePath.trimmed();
    } else {
        rawDest = !options.destinationPath.trimmed().isEmpty()
            ? options.destinationPath.trimmed()
            : defaultRestoreDestination(options.sourcePath);
    }

    if (rawDest.startsWith(QLatin1Char('-')) || !validate::isValidAbsolutePath(rawDest)) {
        plan.blockingErrors.append(
            QStringLiteral("Invalid restore destination '%1' (must be an absolute path without '..' or control chars).")
                .arg(rawDest));
    } else {
        plan.resolvedDestination = QDir::cleanPath(rawDest);
    }

    // 3. Enforce overwrite confirmation gate.
    if (options.overwriteExisting && !options.overwriteConfirmed) {
        plan.blockingErrors.append(
            QStringLiteral("Overwriting existing files is blocked until explicitly confirmed."));
    }

    if (options.inPlace) {
        if (options.overwriteExisting && options.overwriteConfirmed) {
            plan.warnings.append(
                QStringLiteral("In-place restore with overwrite enabled will replace existing files atomically."));
        } else {
            plan.warnings.append(
                QStringLiteral("In-place restore will preserve existing files and only restore missing ones."));
        }
    }

    // 4. Pre-flight disk space check (required = estimated + 10% safety margin).
    if (options.estimatedBytes > 0) {
        const qint64 safetyMargin = qMax<qint64>(1, options.estimatedBytes / 10);
        plan.requiredBytes = options.estimatedBytes + safetyMargin;
    }

    if (availableBytes >= 0) {
        plan.availableBytes = availableBytes;
    } else if (!plan.resolvedDestination.isEmpty()) {
        plan.availableBytes = queryAvailableDiskBytes(plan.resolvedDestination);
    } else {
        plan.availableBytes = -1;
    }

    if (plan.requiredBytes > 0 && plan.availableBytes >= 0 && plan.availableBytes < plan.requiredBytes) {
        plan.blockingErrors.append(
            QStringLiteral("Insufficient free disk space at '%1': need %2 bytes (including safety margin), only %3 bytes available.")
                .arg(plan.resolvedDestination)
                .arg(plan.requiredBytes)
                .arg(plan.availableBytes));
    }

    // 5. Ownership handling.
    const bool applyOwners = options.restoreOwners && runningAsRoot;
    if (options.restoreOwners && !runningAsRoot) {
        plan.needsRootForOwners = true;
        plan.warnings.append(
            QStringLiteral("Restoring original file owners requires elevated privileges; owners will be skipped."));
    }
    if (!options.restoreOwners && runningAsRoot) {
        plan.normalizeOwnershipToUser = true;
    }

    // 6. Final decision & exact `kopia restore` argv generation.
    plan.allowed = plan.blockingErrors.isEmpty();
    if (!plan.allowed)
        return plan;

    QStringList args;
    args << QStringLiteral("restore");

    if (options.overwriteExisting && options.overwriteConfirmed) {
        // Atomic writes are MANDATORY whenever overwrite is explicitly confirmed.
        args << QStringLiteral("--overwrite-files") << QStringLiteral("--overwrite-directories")
             << QStringLiteral("--overwrite-symlinks") << QStringLiteral("--write-files-atomically");
    } else {
        // Non-destructive default: never overwrite existing files/dirs/symlinks.
        args << QStringLiteral("--no-overwrite-files") << QStringLiteral("--no-overwrite-directories")
             << QStringLiteral("--no-overwrite-symlinks") << QStringLiteral("--skip-existing");
        if (options.writeAtomically)
            args << QStringLiteral("--write-files-atomically");
    }

    if (options.writeSparseFiles)
        args << QStringLiteral("--write-sparse-files");
    if (!applyOwners)
        args << QStringLiteral("--skip-owners");
    if (!options.restorePermissions)
        args << QStringLiteral("--skip-permissions");
    if (!options.restoreTimes)
        args << QStringLiteral("--skip-times");
    if (options.ignorePermissionErrors)
        args << QStringLiteral("--ignore-permission-errors");

    args << QStringLiteral("--parallel=%1").arg(qBound(1, options.parallel, 32));
    args << targetObject << plan.resolvedDestination;

    plan.kopiaArgs = args;
    return plan;
}

QString RestorePlanner::redactSecrets(const QString &text) {
    if (text.isEmpty())
        return text;

    QString out = text;

    // 1. Authorization headers (Bearer / Basic / Token)
    static const QRegularExpression authHeaderRe(
        QStringLiteral(R"((Authorization\s*:\s*(?:Bearer|Basic|Token)\s+)[^\r\n\s]+)"),
        QRegularExpression::CaseInsensitiveOption);
    out.replace(authHeaderRe, QStringLiteral(R"(\1[REDACTED])"));

    // 2. X-Api-Key / X-Auth-Token headers
    static const QRegularExpression apiHeaderRe(
        QStringLiteral(R"(((?:X-Api-Key|X-Auth-Token|X-Amz-Security-Token)\s*:\s*)[^\r\n\s]+)"),
        QRegularExpression::CaseInsensitiveOption);
    out.replace(apiHeaderRe, QStringLiteral(R"(\1[REDACTED])"));

    // 3. Embedded credentials in URLs (scheme://user:secret@host)
    static const QRegularExpression urlCredsRe(
        QStringLiteral(R"(\b((?:https?|s3|ftp|davs?|webdavs?)://[^:@\s/]+:)([^@\s/]+)(@))"),
        QRegularExpression::CaseInsensitiveOption);
    out.replace(urlCredsRe, QStringLiteral(R"(\1[REDACTED]\3)"));

    // 4. JSON string values for sensitive keys ("password": "...", "secretAccessKey": "...", etc.)
    static const QRegularExpression jsonSecretRe(
        QStringLiteral(R"((["'](?:password|repoPassword|passphrase|secret|secretKey|secretAccessKey|secret_access_key|accessKey|accessKeyId|access_key_id|sessionToken|session_token|token|apiKey|api_key|authToken|clientSecret|privateKey)["']\s*:\s*["'])([^"']*)(["']))"),
        QRegularExpression::CaseInsensitiveOption);
    out.replace(jsonSecretRe, QStringLiteral(R"(\1[REDACTED]\3)"));

    // 5. CLI flags with space or '=' (--password foo, --password=foo, --token=..., --secret-access-key ...)
    static const QRegularExpression cliFlagRe(
        QStringLiteral(R"((--(?:password|repo-password|passphrase|secret-access-key|access-key|session-token|token|api-key|server-password|server-control-password)(?:=|\s+))(?:"[^"]*"|'[^']*'|\S+))"),
        QRegularExpression::CaseInsensitiveOption);
    out.replace(cliFlagRe, QStringLiteral(R"(\1[REDACTED])"));

    // 6. Env vars & key=value assignments (KOPIA_PASSWORD=..., AWS_SECRET_ACCESS_KEY=..., password=..., etc.)
    static const QRegularExpression envKvRe(
        QStringLiteral(R"(\b((?:KOPIA_PASSWORD|AWS_SECRET_ACCESS_KEY|AWS_ACCESS_KEY_ID|AWS_SESSION_TOKEN|S3_SECRET_KEY|S3_ACCESS_KEY|IDRIVE_SECRET|IDRIVE_ACCESS_KEY|REPO_PASSWORD|password|passphrase|secret_access_key|secretAccessKey|secret_key|secretKey|access_key_id|accessKeyId|access_key|accessKey|session_token|sessionToken|api_key|apiKey|token)\s*=\s*)(?:"[^"]*"|'[^']*'|[^\s,;&]+))"),
        QRegularExpression::CaseInsensitiveOption);
    out.replace(envKvRe, QStringLiteral(R"(\1[REDACTED])"));

    // 7. Standalone AWS / S3 / IDrive access key IDs (AKIA..., ASIA..., AIDA...)
    static const QRegularExpression awsKeyIdRe(QStringLiteral(R"(\b(?:AKIA|ASIA|AIDA)[0-9A-Z]{16}\b)"));
    out.replace(awsKeyIdRe, QStringLiteral("[REDACTED]"));

    return out;
}

} // namespace kairn
