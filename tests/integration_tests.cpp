#include <QFileInfo>
#include <QtTest>

#include "broker_client.h"
#include "hermetic_repo.h"

class KairnIntegrationTests : public QObject {
    Q_OBJECT

private slots:
    void helperBinaryExistsAndHermeticFixtureInitializes() {
#ifdef KAIRN_HELPER_BUILD_PATH
        const QString helperPath = QStringLiteral(KAIRN_HELPER_BUILD_PATH);
        QVERIFY2(QFileInfo::exists(helperPath), qPrintable("Missing helper binary: " + helperPath));
        QCOMPARE(kairn::ProcessBrokerClient::resolveHelperBinary(false, helperPath), helperPath);
#endif
        kairn::HermeticRepo fixture;
        QString err;
        QVERIFY2(fixture.init(&err), qPrintable(err));
        QVERIFY(QFileInfo::exists(fixture.sourceDirPath()));
    }
};

QTEST_MAIN(KairnIntegrationTests)
#include "integration_tests.moc"
