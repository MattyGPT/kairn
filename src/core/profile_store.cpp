#include "profile_store.h"

#include <QDir>
#include <QStandardPaths>

namespace kairn {

ProfileStore::ProfileStore(const QString &storePath)
    : m_storePath(storePath.isEmpty()
                      ? QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/kairn/profiles.json"
                      : storePath) {}

QList<Profile> ProfileStore::discoverProfiles(const QString &, const QString &, const QString &) const { return {}; }

QList<Profile> ProfileStore::loadProfiles(QString *) const { return {}; }

bool ProfileStore::saveProfiles(const QList<Profile> &, QString *error) const {
    if (error)
        *error = QStringLiteral("Not implemented yet.");
    return false;
}

QString ProfileStore::activeProfileId() const { return {}; }

bool ProfileStore::setActiveProfileId(const QString &, QString *error) const {
    if (error)
        *error = QStringLiteral("Not implemented yet.");
    return false;
}

} // namespace kairn
