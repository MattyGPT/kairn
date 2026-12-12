#pragma once

// Main QObject facade exposed to QML as `backend`.
// Foundation stub for Gate 2A; full implementation owned by ui-worker in Stage 2B.

#include "broker_client.h"
#include "filepicker.h"

#include <QObject>
#include <QString>

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString statusHeadline READ statusHeadline NOTIFY statusChanged)
    Q_PROPERTY(bool unlocked READ unlocked NOTIFY unlockedChanged)
    Q_PROPERTY(bool demoMode READ demoMode NOTIFY statusChanged)

public:
    explicit Backend(kairn::IBrokerClient *broker = nullptr, IFilePicker *filePicker = nullptr,
                     bool demoMode = false, QObject *parent = nullptr);
    ~Backend() override = default;

    QString statusHeadline() const { return m_statusHeadline; }
    bool unlocked() const { return m_unlocked; }
    bool demoMode() const { return m_demoMode; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void toggleUnlock();

signals:
    void statusChanged();
    void unlockedChanged();

private:
    kairn::IBrokerClient *m_broker = nullptr;
    IFilePicker *m_filePicker = nullptr;
    bool m_demoMode = false;
    bool m_unlocked = false;
    QString m_statusHeadline;
};
