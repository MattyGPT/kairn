#pragma once

// Hermetic temporary local Kopia repository fixture for integration tests.
// NEVER touches /etc/kopia, systemd units, or external S3 buckets.

#include <QByteArray>
#include <QHash>
#include <QProcessEnvironment>
#include <QString>
#include <QTemporaryDir>

namespace kairn {

class HermeticRepo {
public:
    HermeticRepo();
    ~HermeticRepo();

    bool init(QString *error = nullptr);

    QString rootPath() const { return m_dir.path(); }
    QString repoPath() const { return m_dir.filePath(QStringLiteral("repo")); }
    QString configPath() const { return m_dir.filePath(QStringLiteral("repository.config")); }
    QString sourceDirPath() const { return m_dir.filePath(QStringLiteral("source")); }
    QString restoreDirPath() const { return m_dir.filePath(QStringLiteral("restore")); }
    QString cacheDirPath() const { return m_dir.filePath(QStringLiteral("cache")); }
    QString logDirPath() const { return m_dir.filePath(QStringLiteral("logs")); }
    QString password() const { return QStringLiteral("kairn-test-pass-1234"); }
    QProcessEnvironment kopiaEnvironment() const;

    bool writeSourceFile(const QString &relativePath, const QByteArray &data, QString *error = nullptr) const;
    static QByteArray readFile(const QString &absolutePath, QString *error = nullptr);

    // Applies isolated KOPIA_* environment variables to the current process so
    // spawned kairn-helper processes inherit the hermetic environment; restored on destruction.
    void applyIsolatedEnvironment();
    void restoreEnvironment();

private:
    QTemporaryDir m_dir;
    bool m_envApplied = false;
    QHash<QByteArray, QByteArray> m_savedEnv;
    QHash<QByteArray, bool> m_savedEnvPresent;
};

} // namespace kairn
