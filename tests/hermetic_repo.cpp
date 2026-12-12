#include "hermetic_repo.h"

#include <QDir>

namespace kairn {

HermeticRepo::HermeticRepo() = default;
HermeticRepo::~HermeticRepo() = default;

bool HermeticRepo::init(QString *error) {
    if (!m_dir.isValid()) {
        if (error)
            *error = QStringLiteral("Failed to create temporary directory.");
        return false;
    }
    QDir root(m_dir.path());
    root.mkpath("repo");
    root.mkpath("source");
    root.mkpath("restore");
    root.mkpath("cache");
    root.mkpath("logs");
    return true;
}

QProcessEnvironment HermeticRepo::kopiaEnvironment() const {
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("KOPIA_PASSWORD", password());
    env.insert("KOPIA_CACHE_DIRECTORY", m_dir.filePath("cache"));
    env.insert("KOPIA_LOG_DIR", m_dir.filePath("logs"));
    env.insert("KOPIA_CHECK_FOR_UPDATES", "false");
    return env;
}

} // namespace kairn
