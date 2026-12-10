#pragma once

#include "views/foldercontext.h"

#include <KFileItemDelegate>

#include <functional>
#include <optional>

class KDirOperator;
class KFileItem;

namespace Waypoint
{

/**
 * The KDE file delegate of the tab's folder view, plus a badge with the Git
 * state of each file (specs.md, seções 6.1 e 6.5). It only exists in the
 * views of Br Waypoint: Dolphin and the file dialogs of other programs are
 * not touched.
 *
 * The badge is the state's letter in the state's semantic color, read at
 * paint time, so it follows the color scheme live. A folder that holds
 * changes gets a dot.
 */
class FileStateDelegate : public KFileItemDelegate
{
    Q_OBJECT

public:
    using MarkLookup = std::function<std::optional<FileMark>(const KFileItem &item)>;

    FileStateDelegate(MarkLookup lookup, QObject *parent = nullptr);

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    bool helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option, const QModelIndex &index) override;

    /// Where the badge of an item goes: at the trailing edge, mirrored for right-to-left.
    static QRect badgeRect(const QStyleOptionViewItem &option, const QString &letter);
    static void paintBadge(QPainter *painter, const QStyleOptionViewItem &option, const FileMark &mark);
    /// Tooltip text of a mark.
    static QString describe(const FileMark &mark);

    /**
     * Puts a FileStateDelegate on the view of @p dirOperator now and every
     * time KDirOperator creates a new view (another view mode).
     */
    static void install(KDirOperator *dirOperator, const MarkLookup &lookup);

private:
    std::optional<FileMark> markFor(const QModelIndex &index) const;

    MarkLookup m_lookup;
};

} // namespace Waypoint
