#include "hermetic_repo.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>

namespace kairn {

namespace {

constexpr auto kKopiaBin = "/usr/bin/kopia";

} // namespace

HermeticRepo::HermeticRepo() = default;

HermeticRepo::~HermeticRepo() {
    restoreEnvironment();
}

bool HermeticRepo::init(QString *error) {
    if (!m_dir.isValid()) {
        if (error)
            *error = QStringLiteral("Failed to create temporary directory.");
        return false;
    }

    QDir root(m_dir.path());
    if (!root.mkpath(QStringLiteral("repo")) || !root.mkpath(QStringLiteral("source"))
        || !root.mkpath(QStringLiteral("restore")) || !root.mkpath(QStringLiteral("cache"))
        || !root.mkpath(QStringLiteral("logs"))) {
        if (error)
            *error = QStringLiteral("Failed to create fixture subdirectories.");
        return false;
    }

    // Seed sample files including spaces, subdirectories, >512KB text, and binary bytes.
    if (!writeSourceFile(QStringLiteral("hello.txt"), QByteArrayLiteral("Hello from Kairn v1\n"), error)
        || !writeSourceFile(QStringLiteral("file with spaces.txt"),
                            QByteArrayLiteral("Spaces in filename v1\n"), error)
        || !writeSourceFile(QStringLiteral("sub dir/nested file.txt"),
                            QByteArrayLiteral("Nested content v1\n"), error)) {
        return false;
    }

    // 600 KB text file to verify 512 KB preview truncation.
    QByteArray largeData;
    largeData.reserve(600 * 1024);
    const QByteArray chunk("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcde\n");
    while (largeData.size() < 600 * 1024)
        largeData.append(chunk);
    if (!writeSourceFile(QStringLiteral("large.txt"), largeData, error))
        return false;

    // Binary file with NUL bytes to verify binary detection in preview.
    const QByteArray binData("\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR\x00\x01\x02\x03", 20);
    if (!writeSourceFile(QStringLiteral("binary.bin"), binData, error))
        return false;

    // Initialize isolated local Kopia filesystem repository.
    QProcess proc;
    proc.setProgram(QString::fromLatin1(kKopiaBin));
    proc.setArguments({
        QStringLiteral("repository"),
        QStringLiteral("create"),
        QStringLiteral("filesystem"),
        QStringLiteral("--path=") + repoPath(),
        QStringLiteral("--config-file=") + configPath(),
        QStringLiteral("--no-use-keyring"),
    });
    proc.setProcessEnvironment(kopiaEnvironment());
    proc.start(QIODevice::ReadOnly);
    if (!proc.waitForStarted(10000) || !proc.waitForFinished(30000)) {
        if (error)
            *error = QStringLiteral("Failed to run kopia repository create: ") + proc.errorString();
        return false;
    }
    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        if (error) {
            *error = QStringLiteral("kopia repository create failed (exit %1): %2")
                         .arg(proc.exitCode())
                         .arg(QString::fromUtf8(proc.readAllStandardError() + proc.readAllStandardOutput()));
        }
        return false;
    }

    return true;
}

QProcessEnvironment HermeticRepo::kopiaEnvironment() const {
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("KOPIA_PASSWORD"), password());
    env.insert(QStringLiteral("KOPIA_CACHE_DIRECTORY"), cacheDirPath());
    env.insert(QStringLiteral("KOPIA_LOG_DIR"), logDirPath());
    env.insert(QStringLiteral("KOPIA_CHECK_FOR_UPDATES"), QStringLiteral("false"));
    env.insert(QStringLiteral("KOPIA_USE_KEYRING"), QStringLiteral("false"));
    return env;
}

bool HermeticRepo::writeSourceFile(const QString &relativePath, const QByteArray &data, QString *error) const {
    const QString fullPath = QDir(sourceDirPath()).filePath(relativePath);
    const QString parentDir = QFileInfo(fullPath).path();
    if (!QDir().mkpath(parentDir)) {
        if (error)
            *error = QStringLiteral("Failed to create directory: ") + parentDir;
        return false;
    }
    QFile f(fullPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error)
            *error = QStringLiteral("Failed to write %1: %2").arg(fullPath, f.errorString());
        return false;
    }
    if (f.write(data) != data.size()) {
        if (error)
            *error = QStringLiteral("Short write to ") + fullPath;
        return false;
    }
    f.close();
    return true;
}

QByteArray HermeticRepo::readFile(const QString &absolutePath, QString *error) {
    QFile f(absolutePath);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("Failed to read %1: %2").arg(absolutePath, f.errorString());
        return {};
    }
    return f.readAll();
}

void HermeticRepo::applyIsolatedEnvironment() {
    if (m_envApplied)
        return;

    const QList<QPair<QByteArray, QByteArray>> vars = {
        {"KOPIA_PASSWORD", password().toUtf8()},
        {"KOPIA_CACHE_DIRECTORY", cacheDirPath().toUtf8()},
        {"KOPIA_LOG_DIR", logDirPath().toUtf8()},
        {"KOPIA_CHECK_FOR_UPDATES", "false"},
        {"KOPIA_USE_KEYRING", "false"},
    };

    for (const auto &kv : vars) {
        const bool wasSet = qEnvironmentVariableIsSet(kv.first.constData());
        m_savedEnvPresent.insert(kv.first, wasSet);
        if (wasSet)
            m_savedEnv.insert(kv.first, qgetenv(kv.first.constData()));
        qputenv(kv.first.constData(), kv.second);
    }
    m_envApplied = true;
}

void HermeticRepo::restoreEnvironment() {
    if (!m_envApplied)
        return;
    for (auto it = m_savedEnvPresent.begin(); it != m_savedEnvPresent.end(); ++it) {
        if (it.value())
            qputenv(it.key().constData(), m_savedEnv.value(it.key()));
        else
            qunsetenv(it.key().constData());
    }
    m_savedEnv.clear();
    m_savedEnvPresent.clear();
    m_envApplied = false;
}

} // namespace kairn
