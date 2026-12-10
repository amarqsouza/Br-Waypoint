#include "runner/gitversion.h"

#include <QTest>

using namespace Waypoint;

class TestGitVersion : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void parse_data();
    void parse();
    void minimumIs228();
};

void TestGitVersion::parse_data()
{
    QTest::addColumn<QByteArray>("output");
    QTest::addColumn<QVersionNumber>("version");
    QTest::addColumn<bool>("supported");

    QTest::newRow("trixie") << QByteArray("git version 2.47.3\n") << QVersionNumber(2, 47, 3) << true;
    QTest::newRow("exact minimum") << QByteArray("git version 2.28.0") << QVersionNumber(2, 28, 0) << true;
    QTest::newRow("minimum without patch") << QByteArray("git version 2.28") << QVersionNumber(2, 28) << true;
    QTest::newRow("too old for init -b") << QByteArray("git version 2.27.1") << QVersionNumber(2, 27, 1) << false;
    QTest::newRow("porcelain v2 only") << QByteArray("git version 2.11.0") << QVersionNumber(2, 11, 0) << false;
    QTest::newRow("vendor suffix") << QByteArray("git version 2.39.2 (Apple Git-143)") << QVersionNumber(2, 39, 2) << true;
    QTest::newRow("dotted suffix") << QByteArray("git version 2.47.3.windows.1") << QVersionNumber(2, 47, 3) << true;
    QTest::newRow("not git") << QByteArray("bash: git: command not found") << QVersionNumber() << false;
    QTest::newRow("empty") << QByteArray() << QVersionNumber() << false;
    QTest::newRow("no number") << QByteArray("git version unknown") << QVersionNumber() << false;
}

void TestGitVersion::parse()
{
    QFETCH(QByteArray, output);
    QFETCH(QVersionNumber, version);
    QFETCH(bool, supported);

    const QVersionNumber parsed = parseGitVersion(output);
    QCOMPARE(parsed, version);
    QCOMPARE(isSupportedGitVersion(parsed), supported);
}

void TestGitVersion::minimumIs228()
{
    QCOMPARE(minimumGitVersion, QVersionNumber(2, 28, 0));
}

QTEST_GUILESS_MAIN(TestGitVersion)

#include "tst_gitversion.moc"
