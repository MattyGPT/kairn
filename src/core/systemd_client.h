#pragma once

// Unprivileged systemd unit/timer D-Bus reader, journalctl JSON run parser,
// failure classifier, and atomic systemd timer drop-in editor.
// Core-only (no GUI dependencies). Owned by engine-worker in Stage 2B.

#include "types.h"

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

namespace kairn {

class SystemdClient : public QObject {
    Q_OBJECT

public:
    explicit SystemdClient(QObject *parent = nullptr);
    ~SystemdClient() override;

    SystemdStatus queryStatus(const QString &serviceName, const QString &timerName) const;
    QList<BackupRun> queryRuns(const QString &serviceName, int limit = 30) const;

    static QList<BackupRun> parseJournalJsonLines(const QByteArray &jsonl);
    static DiagnosticIssue classifyFailure(const QString &logText, const QDateTime &timestamp = {});
    static QString generateTimerDropIn(const QString &onCalendar, const QString &randomizedDelay, bool persistent);
    static bool validateCalendarExpression(const QString &expr, QStringList *nextRuns = nullptr,
                                           QString *error = nullptr);
    static bool applyTimerDropInAtomically(const QString &timerName, const QString &onCalendar,
                                           const QString &randomizedDelay, bool persistent,
                                           const QString &dropInDirOverride = {}, QString *error = nullptr);

    void startWatching(const QString &serviceName, const QString &timerName);
    void stopWatching();

signals:
    void statusChanged(const kairn::SystemdStatus &status);
    void liveLogLine(const QString &line);

private slots:
    void onUnitPropertiesChanged();
    void onJournalReadyRead();

private:
    QString m_serviceName;
    QString m_timerName;
    QString m_serviceObjectPath;
    QString m_timerObjectPath;
    QProcess *m_journalProcess = nullptr;
    QByteArray m_journalBuffer;
};

} // namespace kairn
