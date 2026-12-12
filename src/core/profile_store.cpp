#include "profile_store.h"

#include "wrapper_config.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QStandardPaths>

namespace kairn {

namespace {

constexpr int kStoreSchemaVersion = 1;

bool readStoreObject(const QString &storePath, QJsonObject *out, QString *error) {
    if (!out)
        return false;
    *out = QJsonObject{};

    QFile f(storePath);
    if (!f.exists())
        return true;
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("Failed to read profile store '%1': %2").arg(storePath, f.errorString());
        return false;
    }

    const QByteArray data = f.readAll().trimmed();
    if (data.isEmpty())
        return true;

    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error)
            *error = QStringLiteral("Invalid JSON in profile store '%1': %2").arg(storePath, parseErr.errorString());
        return false;
    }
    *out = doc.object();
    return true;
}

bool writeStoreObject(const QString &storePath, const QJsonObject &obj, QString *error) {
    const QString parentDir = QFileInfo(storePath).absolutePath();
    if (!QDir().mkpath(parentDir)) {
        if (error)
            *error = QStringLiteral("Failed to create profile store directory: ") + parentDir;
        return false;
    }

    const QByteArray bytes = QJsonDocument(obj).toJson(QJsonDocument::Indented);
    QSaveFile save(storePath);
    save.setDirectWriteFallback(false);
    if (!save.open(QIODevice::WriteOnly)) {
        if (error)
            *error = QStringLiteral("Failed to open atomic save file for '%1': %2").arg(storePath, save.errorString());
        return false;
    }
    if (save.write(bytes) != bytes.size()) {
        save.cancelWriting();
        if (error)
            *error = QStringLiteral("Failed to write profile store '%1': %2").arg(storePath, save.errorString());
        return false;
    }
    if (!save.commit()) {
        if (error)
            *error = QStringLiteral("Failed to atomically commit profile store '%1': %2")
                         .arg(storePath, save.errorString());
        return false;
    }
    return true;
}

} // namespace

ProfileStore::ProfileStore(const QString &storePath)
    : m_storePath(storePath.isEmpty()
                      ? QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
                            + QStringLiteral("/kairn/profiles.json")
                      : storePath) {}

QList<Profile> ProfileStore::discoverProfiles(const QString &systemConfigPath, const QString &userConfigPath,
                                              const QString &wrapperPath) const {
    QList<Profile> discovered;

    // 1. System profile auto-discovery.
    // Note: On hardened Linux systems /etc/kopia is 0700 root:root, so an unprivileged
    // user cannot stat /etc/kopia/repository.config directly. We also detect the system
    // profile when the readable wrapper script references systemConfigPath or when the
    // default /etc/kopia directory + kopia-backup.service unit exist.
    bool hasSystemProfile = false;
    WrapperConfig wrapperCfg;
    bool hasWrapper = false;

    if (!wrapperPath.isEmpty() && QFileInfo::exists(wrapperPath)) {
        hasWrapper = true;
        wrapperCfg = WrapperConfigEditor::parseFile(wrapperPath);
    }

    if (!systemConfigPath.isEmpty()) {
        if (QFileInfo::exists(systemConfigPath)) {
            hasSystemProfile = true;
        } else if (hasWrapper && !wrapperCfg.configPath.isEmpty() && wrapperCfg.configPath == systemConfigPath) {
            hasSystemProfile = true;
        } else if (systemConfigPath == QStringLiteral("/etc/kopia/repository.config")
                   && QFileInfo::exists(QStringLiteral("/etc/kopia"))
                   && QFileInfo::exists(QStringLiteral("/etc/systemd/system/kopia-backup.service"))) {
            hasSystemProfile = true;
        }
    }

    if (hasSystemProfile) {
        Profile sys;
        sys.id = QStringLiteral("system-default");
        sys.name = QStringLiteral("System Repository");
        sys.mode = ProfileMode::System;
        sys.configPath = systemConfigPath;
        sys.serviceName = QStringLiteral("kopia-backup.service");
        sys.timerName = QStringLiteral("kopia-backup.timer");
        sys.failureLogPath = QStringLiteral("/var/lib/kopia-backup/last-failure.log");
        sys.autoDiscovered = true;

        if (hasWrapper) {
            sys.wrapperScriptPath = wrapperPath;
            sys.readOnlyWrapper = !wrapperCfg.editable;
            sys.managedSources = wrapperCfg.localPaths + wrapperCfg.synologyPaths;
        }
        discovered.append(sys);
    }

    // 2. User profile auto-discovery (~/.config/kopia/repository.config).
    const QString effectiveUserConfig = userConfigPath.isEmpty()
        ? (QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/kopia/repository.config"))
        : userConfigPath;

    if (!effectiveUserConfig.isEmpty() && QFileInfo::exists(effectiveUserConfig)) {
        Profile user;
        user.id = QStringLiteral("user-default");
        user.name = QStringLiteral("User Repository");
        user.mode = ProfileMode::User;
        user.configPath = effectiveUserConfig;
        user.autoDiscovered = true;
        discovered.append(user);
    }

    return discovered;
}

QList<Profile> ProfileStore::loadProfiles(QString *error) const {
    QJsonObject root;
    if (!readStoreObject(m_storePath, &root, error))
        return {};

    QList<Profile> profiles;
    const QJsonArray arr = root.value(QStringLiteral("profiles")).toArray();
    profiles.reserve(arr.size());
    for (const QJsonValue &v : arr) {
        if (v.isObject())
            profiles.append(Profile::fromJson(v.toObject()));
    }
    return profiles;
}

bool ProfileStore::saveProfiles(const QList<Profile> &profiles, QString *error) const {
    QJsonObject root;
    // Preserve existing activeProfileId if present.
    QString readErr;
    readStoreObject(m_storePath, &root, &readErr);

    QJsonArray arr;
    for (const Profile &p : profiles)
        arr.append(p.toJson());

    root.insert(QStringLiteral("version"), kStoreSchemaVersion);
    root.insert(QStringLiteral("profiles"), arr);
    return writeStoreObject(m_storePath, root, error);
}

QString ProfileStore::activeProfileId() const {
    QJsonObject root;
    if (!readStoreObject(m_storePath, &root, nullptr))
        return {};
    return root.value(QStringLiteral("activeProfileId")).toString();
}

bool ProfileStore::setActiveProfileId(const QString &id, QString *error) const {
    QJsonObject root;
    QString readErr;
    readStoreObject(m_storePath, &root, &readErr);

    root.insert(QStringLiteral("version"), kStoreSchemaVersion);
    root.insert(QStringLiteral("activeProfileId"), id);
    return writeStoreObject(m_storePath, root, error);
}

} // namespace kairn
