#pragma once

// Hermetic temporary local Kopia repository fixture for integration tests.
// NEVER touches /etc/kopia, systemd units, or external S3 buckets.
// Owned by helper-worker in Stage 2B.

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
    QString repoPath() const { return m_dir.filePath("repo"); }
    QString configPath() const { return m_dir.filePath("repository.config"); }
    QString sourceDirPath() const { return m_dir.filePath("source"); }
    QString restoreDirPath() const { return m_dir.filePath("restore"); }
    QString password() const { return QStringLiteral("kairn-test-pass-1234"); }
    QProcessEnvironment kopiaEnvironment() const;

private:
    QTemporaryDir m_dir;
};

} // namespace kairn
