#include "backend.h"

Backend::Backend(kairn::IBrokerClient *broker, IFilePicker *filePicker, bool demoMode, QObject *parent)
    : QObject(parent),
      m_broker(broker),
      m_filePicker(filePicker),
      m_demoMode(demoMode),
      m_statusHeadline(tr("Ready")) {}

void Backend::refresh() {
    emit statusChanged();
}

void Backend::toggleUnlock() {
    m_unlocked = !m_unlocked;
    emit unlockedChanged();
}
