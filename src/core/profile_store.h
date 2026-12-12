#pragma once

// Auto-discovery and atomic persistence of Kairn backup profiles (~/.config/kairn/profiles.json).
// Core-only (no GUI dependencies). Owned by engine-worker in Stage 2B.

#include "types.h"

#include <QList>
#include <QString>

namespace kairn {

class ProfileStore {
public:
    explicit ProfileStore(const QString &storePath = {});

    QString storePath() const { return m_storePath; }

    QList<Profile> discoverProfiles(const QString &systemConfigPath = QStringLiteral("/etc/kopia/repository.config"),
                                    const QString &userConfigPath = {},
                                    const QString &wrapperPath = QStringLiteral("/usr/local/bin/kopia-backup")) const;

    QList<Profile> loadProfiles(QString *error = nullptr) const;
    bool saveProfiles(const QList<Profile> &profiles, QString *error = nullptr) const;

    QString activeProfileId() const;
    bool setActiveProfileId(const QString &id, QString *error = nullptr) const;

private:
    QString m_storePath;
};

} // namespace kairn
