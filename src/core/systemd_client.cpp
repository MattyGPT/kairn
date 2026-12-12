#include "systemd_client.h"

namespace kairn {

SystemdClient::SystemdClient(QObject *parent) : QObject(parent) {}

SystemdClient::~SystemdClient() { stopWatching(); }

SystemdStatus SystemdClient::queryStatus(const QString &serviceName, const QString &timerName) const {
    SystemdStatus s;
    s.serviceName = serviceName;
    s.timerName = timerName;
    return s;
}

QList<BackupRun> SystemdClient::queryRuns(const QString &, int) const { return {}; }

QList<BackupRun> SystemdClient::parseJournalJsonLines(const QByteArray &) { return {}; }

DiagnosticIssue SystemdClient::classifyFailure(const QString &, const QDateTime &timestamp) {
    DiagnosticIssue issue;
    issue.timestamp = timestamp;
    return issue;
}

QString SystemdClient::generateTimerDropIn(const QString &, const QString &, bool) { return {}; }

bool SystemdClient::validateCalendarExpression(const QString &, QStringList *, QString *) { return false; }

bool SystemdClient::applyTimerDropInAtomically(const QString &, const QString &, const QString &, bool, const QString &,
                                               QString *error) {
    if (error)
        *error = QStringLiteral("Not implemented yet.");
    return false;
}

void SystemdClient::startWatching(const QString &serviceName, const QString &timerName) {
    m_serviceName = serviceName;
    m_timerName = timerName;
}

void SystemdClient::stopWatching() {
    if (m_journalProcess) {
        m_journalProcess->kill();
        m_journalProcess->waitForFinished(500);
        m_journalProcess->deleteLater();
        m_journalProcess = nullptr;
    }
}

} // namespace kairn
