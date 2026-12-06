#include "onboardingstore.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

class OnboardingStoreTests : public QObject
{
    Q_OBJECT
private slots:
    void perPagePersistence();
    void invalidKeys();
    void failedSaveDoesNotMarkSeen();
    void disableAllPreservesPageHistory();
};

void OnboardingStoreTests::perPagePersistence()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
    QCoreApplication::setOrganizationName(QStringLiteral("onboarding-test"));
    QCoreApplication::setApplicationName(QStringLiteral("onboarding-test"));
    QVERIFY(!OnboardingStore::seen(QStringLiteral("editor")));
    QVERIFY(!OnboardingStore::seen(QStringLiteral("settings")));
    QVERIFY(OnboardingStore::finish(QStringLiteral("editor")));
    QVERIFY(OnboardingStore::seen(QStringLiteral("editor")));
    QVERIFY(!OnboardingStore::seen(QStringLiteral("settings")));
    QVERIFY(OnboardingStore::finish(QStringLiteral("settings")));
    QVERIFY(OnboardingStore::seen(QStringLiteral("editor")));
    QVERIFY(OnboardingStore::seen(QStringLiteral("settings")));
}

void OnboardingStoreTests::invalidKeys()
{
    QVERIFY(!OnboardingStore::finish(QString()));
    QVERIFY(!OnboardingStore::finish(QStringLiteral("../editor")));
    QVERIFY(!OnboardingStore::seen(QStringLiteral("../editor")));
}

void OnboardingStoreTests::failedSaveDoesNotMarkSeen()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString blockedPath = QDir(directory.path()).filePath(QStringLiteral("not-a-directory"));
    QFile blocked(blockedPath);
    QVERIFY(blocked.open(QIODevice::WriteOnly));
    blocked.close();
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, blockedPath);
    QCoreApplication::setOrganizationName(QStringLiteral("onboarding-failure-test"));
    QCoreApplication::setApplicationName(QStringLiteral("onboarding-failure-test"));
    QVERIFY(!OnboardingStore::finish(QStringLiteral("editor")));
    QVERIFY(!OnboardingStore::seen(QStringLiteral("editor")));
    QVERIFY(!OnboardingStore::disable());
    QVERIFY(!OnboardingStore::disabled());
}

void OnboardingStoreTests::disableAllPreservesPageHistory()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
    QCoreApplication::setOrganizationName(QStringLiteral("onboarding-disabled-test"));
    QCoreApplication::setApplicationName(QStringLiteral("onboarding-disabled-test"));
    QVERIFY(OnboardingStore::finish(QStringLiteral("editor")));
    QVERIFY(!OnboardingStore::disabled());
    QVERIFY(OnboardingStore::disable());
    QVERIFY(OnboardingStore::disabled());
    QVERIFY(OnboardingStore::seen(QStringLiteral("editor")));
    QVERIFY(!OnboardingStore::seen(QStringLiteral("settings")));
    QSettings settings;
    QVERIFY(settings.value(QStringLiteral("onboardingDisabled")).toBool());
}

QTEST_GUILESS_MAIN(OnboardingStoreTests)
#include "onboardingstore_tests.moc"
