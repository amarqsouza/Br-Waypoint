#include "theme/statecolors.h"

#include <KColorScheme>
#include <KSharedConfig>

#include <QApplication>
#include <QMap>
#include <QSet>
#include <QTest>

using namespace Waypoint;

namespace
{
const QList<FileState> allStates{FileState::New, FileState::Modified, FileState::Removed, FileState::Conflicted, FileState::Ignored};

/** Does what KColorSchemeManager does when the user picks a scheme. */
void activateScheme(const QString &path)
{
    qApp->setProperty("KDE_COLOR_SCHEME_PATH", path);
    qApp->setPalette(KColorScheme::createApplicationPalette(KSharedConfig::openConfig(path)));
}
} // namespace

/**
 * specs.md, seção 17.1: switching the application palette from light to dark
 * changes the file state colors too. This catches fixed colors in the code.
 */
class TestStateColors : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void colorsFollowTheActiveScheme();
    void colorNeverStandsAlone();
};

void TestStateColors::colorsFollowTheActiveScheme()
{
    const QString light = QFINDTESTDATA("data/light.colors");
    const QString dark = QFINDTESTDATA("data/dark.colors");
    QVERIFY(!light.isEmpty());
    QVERIFY(!dark.isEmpty());

    activateScheme(light);
    QCOMPARE(StateColors::foreground(FileState::New), QColor(0, 120, 0));
    QCOMPARE(StateColors::foreground(FileState::Modified), QColor(170, 100, 0));
    QCOMPARE(StateColors::foreground(FileState::Removed), QColor(180, 0, 0));
    QCOMPARE(StateColors::foreground(FileState::Conflicted), QColor(180, 0, 0));
    QCOMPARE(StateColors::foreground(FileState::Ignored), QColor(110, 110, 110));
    QMap<FileState, QColor> lightColors;
    for (FileState state : allStates) {
        lightColors.insert(state, StateColors::foreground(state));
    }

    activateScheme(dark);
    QCOMPARE(StateColors::foreground(FileState::New), QColor(110, 230, 110));
    QCOMPARE(StateColors::foreground(FileState::Modified), QColor(255, 190, 90));
    QCOMPARE(StateColors::foreground(FileState::Removed), QColor(255, 110, 110));
    QCOMPARE(StateColors::foreground(FileState::Conflicted), QColor(255, 110, 110));
    QCOMPARE(StateColors::foreground(FileState::Ignored), QColor(150, 150, 150));
    for (FileState state : allStates) {
        QVERIFY2(StateColors::foreground(state) != lightColors.value(state), "a state color did not follow the scheme");
    }
}

void TestStateColors::colorNeverStandsAlone()
{
    // specs.md, seção 6.5: every state also has a letter, all different.
    QSet<QString> letters;
    for (FileState state : allStates) {
        QVERIFY(!StateColors::letter(state).isEmpty());
        QVERIFY(!StateColors::description(state).isEmpty());
        letters.insert(StateColors::letter(state));
    }
    QCOMPARE(letters.size(), allStates.size());
}

QTEST_MAIN(TestStateColors)

#include "tst_statecolors.moc"
