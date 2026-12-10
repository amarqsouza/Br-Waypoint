#include "filestatedelegate.h"

#include <KDirModel>
#include <KDirOperator>
#include <KFileItem>
#include <KLocalizedString>

#include <QAbstractItemView>
#include <QHelpEvent>
#include <QMetaProperty>
#include <QPainter>
#include <QStyle>
#include <QToolTip>

#include <algorithm>

namespace Waypoint
{

namespace
{
constexpr int badgeMargin = 3;
constexpr qreal badgeRadius = 3.0;

QFont badgeFont(const QStyleOptionViewItem &option)
{
    QFont font = option.font;
    font.setBold(true);
    return font;
}

QPalette::ColorGroup colorGroup(const QStyleOptionViewItem &option)
{
    if (!(option.state & QStyle::State_Enabled)) {
        return QPalette::Disabled;
    }
    return (option.state & QStyle::State_Active) ? QPalette::Active : QPalette::Inactive;
}
} // namespace

FileStateDelegate::FileStateDelegate(MarkLookup lookup, QObject *parent)
    : KFileItemDelegate(parent)
    , m_lookup(std::move(lookup))
{
}

std::optional<FileMark> FileStateDelegate::markFor(const QModelIndex &index) const
{
    // Only the name column carries the mark.
    if (!m_lookup || !index.isValid() || index.column() != 0) {
        return std::nullopt;
    }
    const KFileItem item = index.data(KDirModel::FileItemRole).value<KFileItem>();
    if (item.isNull()) {
        return std::nullopt;
    }
    return m_lookup(item);
}

QRect FileStateDelegate::badgeRect(const QStyleOptionViewItem &option, const QString &letter)
{
    const QFontMetrics metrics(badgeFont(option));
    const int height = metrics.height();
    const int width = std::max(height, metrics.horizontalAdvance(letter) + metrics.averageCharWidth());
    const int left = option.rect.right() - badgeMargin - width + 1;
    const int top = option.decorationPosition == QStyleOptionViewItem::Top ? option.rect.top() + badgeMargin
                                                                            : option.rect.top() + (option.rect.height() - height) / 2;
    // Laid out left to right, then mirrored for right-to-left languages.
    return QStyle::visualRect(option.direction, option.rect, QRect(left, top, width, height));
}

void FileStateDelegate::paintBadge(QPainter *painter, const QStyleOptionViewItem &option, const FileMark &mark)
{
    // Colors come from the palette and the KDE color scheme at paint time,
    // so the badge follows the light, dark or system scheme live.
    const QColor color = StateColors::foreground(mark.state, colorGroup(option));
    const QColor background = option.palette.color(colorGroup(option), QPalette::Base);
    const QString letter = mark.emptyFolder ? QStringLiteral("∅") : StateColors::letter(mark.state);
    const QRect rect = badgeRect(option, letter);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    if (mark.containsChanges) {
        const int diameter = std::max(4, rect.height() / 2);
        const QRect dot(rect.center().x() - diameter / 2, rect.center().y() - diameter / 2, diameter, diameter);
        painter->setPen(Qt::NoPen);
        painter->setBrush(color);
        painter->drawEllipse(dot);
    } else {
        painter->setPen(QPen(color, 1));
        painter->setBrush(background);
        painter->drawRoundedRect(QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5), badgeRadius, badgeRadius);
        painter->setFont(badgeFont(option));
        painter->drawText(rect, Qt::AlignCenter, letter);
    }
    painter->restore();
}

QString FileStateDelegate::describe(const FileMark &mark)
{
    if (mark.containsChanges) {
        return i18nc("@info:tooltip state of a folder", "Contains pending changes");
    }
    if (mark.emptyFolder) {
        return i18nc("@info:tooltip state of a folder", "Not sent (empty folder)");
    }
    return StateColors::description(mark.state);
}

void FileStateDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const std::optional<FileMark> mark = markFor(index);
    if (!mark) {
        KFileItemDelegate::paint(painter, option, index);
        return;
    }

    QStyleOptionViewItem itemOption(option);
    if (option.decorationPosition != QStyleOptionViewItem::Top) {
        // In list and detail views the name gives room to the badge instead of running under it.
        const int reserved = badgeRect(option, mark->emptyFolder ? QStringLiteral("∅") : StateColors::letter(mark->state)).width() + 2 * badgeMargin;
        if (option.direction == Qt::RightToLeft) {
            itemOption.rect.setLeft(itemOption.rect.left() + reserved);
        } else {
            itemOption.rect.setRight(itemOption.rect.right() - reserved);
        }
    }
    KFileItemDelegate::paint(painter, itemOption, index);
    paintBadge(painter, option, *mark);
}

bool FileStateDelegate::helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option, const QModelIndex &index)
{
    if (event && event->type() == QEvent::ToolTip) {
        if (const std::optional<FileMark> mark = markFor(index)) {
            const KFileItem item = index.data(KDirModel::FileItemRole).value<KFileItem>();
            QToolTip::showText(event->globalPos(), i18nc("@info:tooltip file name, then its Git state", "%1 — %2", item.text(), describe(*mark)), view);
            return true;
        }
    }
    return KFileItemDelegate::helpEvent(event, view, option, index);
}

void FileStateDelegate::install(KDirOperator *dirOperator, const MarkLookup &lookup)
{
    auto apply = [lookup](QAbstractItemView *view) {
        if (!view || qobject_cast<FileStateDelegate *>(view->itemDelegate())) {
            return;
        }
        auto *delegate = new FileStateDelegate(lookup, view);
        // Keep what KDirOperator set on its own delegate (sizes, wrapping...).
        if (const auto *original = qobject_cast<KFileItemDelegate *>(view->itemDelegate())) {
            const QMetaObject &meta = KFileItemDelegate::staticMetaObject;
            for (int i = QAbstractItemDelegate::staticMetaObject.propertyCount(); i < meta.propertyCount(); ++i) {
                const QMetaProperty property = meta.property(i);
                if (property.isWritable()) {
                    property.write(delegate, property.read(original));
                }
            }
        }
        // The original stays alive, owned by the view, in case KDirOperator still refers to it.
        view->setItemDelegate(delegate);
    };
    QObject::connect(dirOperator, &KDirOperator::viewChanged, dirOperator, apply);
    apply(dirOperator->view());
}

} // namespace Waypoint
