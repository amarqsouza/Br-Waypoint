#include "runner/gitrunner.h"
#include "views/filestatedelegate.h"
#include "views/folderview.h"

#include <KColorScheme>
#include <KDirModel>
#include <KDirOperator>
#include <KFileItem>
#include <KFilePlacesModel>
#include <KSharedConfig>

#include <QAbstractItemView>
#include <QApplication>
#include <QImage>
#include <QListView>
#include <QPainter>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace Waypoint;

namespace
{
void activateScheme(const QString &path)
{
    qApp->setProperty("KDE_COLOR_SCHEME_PATH", path);
    qApp->setPalette(KColorScheme::createApplicationPalette(KSharedConfig::openConfig(path)));
}

bool containsColor(const QImage &image, const QColor &color)
{
    const QRgb wanted = color.rgb();
    for (int y = 0; y < image.height(); ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            if ((line[x] & 0x00ffffff) == (wanted & 0x00ffffff)) {
                return true;
            }
        }
    }
    return false;
}
} // namespace

/**
 * The file state badge (specs.md, seções 6.1 e 6.5): only on Br Waypoint's
 * own views, and painted with the colors of the active scheme.
 */
class TestFileStateDelegate : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void installedOnEveryView();
    void badgeFollowsTheColorScheme();
    void badgeIsMirroredRightToLeft();

private:
    QImage paintItem(FileStateDelegate &delegate, const QModelIndex &index, Qt::LayoutDirection direction = Qt::LeftToRight);

    QTemporaryDir m_dir;
    QListView m_widget;
};

void TestFileStateDelegate::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QVERIFY(m_dir.isValid());
}

void TestFileStateDelegate::installedOnEveryView()
{
    // The tab's own view, as the app builds it.
    GitRunner runner;
    KFilePlacesModel places;
    FolderView tab(&runner, &places, QUrl::fromLocalFile(m_dir.path()));
    tab.show();
    KDirOperator *dirOperator = tab.dirOperator();
    QVERIFY(QTest::qWaitFor([dirOperator] {
        return dirOperator->view() != nullptr;
    }));
    QVERIFY(qobject_cast<FileStateDelegate *>(dirOperator->view()->itemDelegate()));

    for (KFile::FileView mode : {KFile::Simple, KFile::Detail, KFile::Tree, KFile::DetailTree}) {
        dirOperator->setViewMode(mode);
        QVERIFY(QTest::qWaitFor([dirOperator] {
            return dirOperator->view() && qobject_cast<FileStateDelegate *>(dirOperator->view()->itemDelegate());
        }));
    }
}

QImage TestFileStateDelegate::paintItem(FileStateDelegate &delegate, const QModelIndex &index, Qt::LayoutDirection direction)
{
    QImage image(240, 32, QImage::Format_RGB32);
    image.fill(qApp->palette().color(QPalette::Base));
    QStyleOptionViewItem option;
    option.widget = &m_widget; // KFileItemDelegate reads the style from it
    option.rect = image.rect();
    option.palette = qApp->palette();
    option.font = qApp->font();
    option.fontMetrics = QFontMetrics(option.font);
    option.state = QStyle::State_Enabled | QStyle::State_Active;
    option.decorationPosition = QStyleOptionViewItem::Left;
    option.direction = direction;
    QPainter painter(&image);
    delegate.paint(&painter, option, index);
    painter.end();
    return image;
}

void TestFileStateDelegate::badgeFollowsTheColorScheme()
{
    const QString light = QFINDTESTDATA("data/light.colors");
    const QString dark = QFINDTESTDATA("data/dark.colors");
    QVERIFY(!light.isEmpty() && !dark.isEmpty());

    QStandardItemModel model;
    auto *item = new QStandardItem(QStringLiteral("novo.txt"));
    item->setData(QVariant::fromValue(KFileItem(QUrl::fromLocalFile(m_dir.filePath(QStringLiteral("novo.txt"))))), KDirModel::FileItemRole);
    model.appendRow(item);

    FileStateDelegate delegate([](const KFileItem &) -> std::optional<FileMark> {
        return FileMark{FileState::New, false};
    });

    activateScheme(light);
    const QColor lightNew = StateColors::foreground(FileState::New);
    QImage image = paintItem(delegate, model.index(0, 0));
    QVERIFY2(containsColor(image, lightNew), "the badge is not painted with the scheme's color");

    activateScheme(dark);
    const QColor darkNew = StateColors::foreground(FileState::New);
    QVERIFY(darkNew != lightNew);
    image = paintItem(delegate, model.index(0, 0));
    QVERIFY2(containsColor(image, darkNew), "the badge did not follow the new scheme");
    QVERIFY2(!containsColor(image, lightNew), "the badge kept a color of the old scheme");
}

void TestFileStateDelegate::badgeIsMirroredRightToLeft()
{
    QStyleOptionViewItem option;
    option.rect = QRect(0, 0, 200, 30);
    option.font = qApp->font();
    option.direction = Qt::LeftToRight;
    const QRect leftToRight = FileStateDelegate::badgeRect(option, QStringLiteral("N"));
    option.direction = Qt::RightToLeft;
    const QRect rightToLeft = FileStateDelegate::badgeRect(option, QStringLiteral("N"));
    QVERIFY(leftToRight.left() > option.rect.center().x());
    QVERIFY(rightToLeft.right() < option.rect.center().x());
}

QTEST_MAIN(TestFileStateDelegate)

#include "tst_filestatedelegate.moc"
