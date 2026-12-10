#include "repositorypanel.h"

#include "operations/statusoperation.h"
#include "runner/gitrunner.h"
#include "sidebar/repositorylist.h"
#include "sidebar/repositoryscandialog.h"

#include <KColorScheme>
#include <KLocalizedString>
#include <KMessageBox>
#include <KStandardGuiItem>

#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QTreeView>
#include <QVBoxLayout>

namespace Waypoint
{

namespace
{
/**
 * Draws ● at the trailing edge of a repository with changes, and greys out
 * a repository whose folder is gone. Colors are read at paint time from the
 * KDE color scheme, so they follow live scheme changes (specs.md, seção 6.5).
 */
class RepositoryItemDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const bool hasChanges = index.data(RepositoryPanel::HasChangesRole).toBool();
        if (!hasChanges) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }
        const int diameter = std::max(6, option.fontMetrics.height() / 2);
        const int reserved = diameter * 3;
        QStyleOptionViewItem itemOption(option);
        QRect dot(0, option.rect.top() + (option.rect.height() - diameter) / 2, diameter, diameter);
        if (option.direction == Qt::RightToLeft) {
            itemOption.rect.setLeft(itemOption.rect.left() + reserved);
            dot.moveLeft(option.rect.left() + diameter);
        } else {
            itemOption.rect.setRight(itemOption.rect.right() - reserved);
            dot.moveRight(option.rect.right() - diameter);
        }
        QStyledItemDelegate::paint(painter, itemOption, index);

        const KColorScheme scheme(option.state & QStyle::State_Active ? QPalette::Active : QPalette::Inactive, KColorScheme::View);
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(Qt::NoPen);
        painter->setBrush(scheme.foreground(KColorScheme::NeutralText));
        painter->drawEllipse(dot);
        painter->restore();
    }

protected:
    void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override
    {
        QStyledItemDelegate::initStyleOption(option, index);
        if (index.data(RepositoryPanel::MissingRole).toBool()) {
            const KColorScheme scheme(QPalette::Active, KColorScheme::View);
            option->palette.setBrush(QPalette::Text, scheme.foreground(KColorScheme::InactiveText));
        }
    }
};

QString displayName(const QString &root)
{
    const QString name = QFileInfo(root).fileName();
    return name.isEmpty() ? root : name;
}
} // namespace

RepositoryPanel::RepositoryPanel(RepositoryList *list, GitRunner *runner, QWidget *parent)
    : QWidget(parent)
    , m_list(list)
    , m_runner(runner)
    , m_view(new QTreeView(this))
    , m_model(new QStandardItemModel(this))
{
    auto *title = new QLabel(i18nc("@title side panel section", "Repositories"), this);
    QFont titleFont = title->font();
    titleFont.setBold(true);
    title->setFont(titleFont);

    m_checkButton = new QToolButton(this);
    m_checkButton->setIcon(QIcon::fromTheme(QStringLiteral("view-refresh")));
    m_checkButton->setToolTip(i18nc("@info:tooltip", "Check the listed repositories for pending changes and commits not sent"));
    m_checkButton->setAutoRaise(true);
    connect(m_checkButton, &QToolButton::clicked, this, &RepositoryPanel::checkForChanges);

    auto *header = new QHBoxLayout;
    header->addWidget(title, 1);
    header->addWidget(m_checkButton);

    m_view->setModel(m_model);
    m_view->setHeaderHidden(true);
    m_view->setRootIsDecorated(false);
    m_view->setItemsExpandable(false);
    m_view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_view->setContextMenuPolicy(Qt::CustomContextMenu);
    m_view->setItemDelegate(new RepositoryItemDelegate(m_view));
    connect(m_view, &QTreeView::clicked, this, &RepositoryPanel::itemClicked);
    connect(m_view, &QTreeView::customContextMenuRequested, this, &RepositoryPanel::showContextMenu);

    m_findButton = new QPushButton(QIcon::fromTheme(QStringLiteral("folder-open")), i18nc("@action:button", "Find Repositories in a Folder…"), this);
    connect(m_findButton, &QPushButton::clicked, this, &RepositoryPanel::findRepositories);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addLayout(header);
    layout->addWidget(m_view, 1);
    layout->addWidget(m_findButton);

    connect(m_list, &RepositoryList::changed, this, &RepositoryPanel::rebuild);
    rebuild();
}

void RepositoryPanel::rebuild()
{
    m_model->clear();
    auto addGroup = [this](const QString &title, const QStringList &roots) {
        if (roots.isEmpty()) {
            return;
        }
        auto *group = new QStandardItem(title);
        group->setSelectable(false);
        group->setEditable(false);
        QFont font = group->font();
        font.setBold(true);
        group->setFont(font);
        for (const QString &root : roots) {
            auto *item = new QStandardItem(QIcon::fromTheme(QStringLiteral("folder-git"), QIcon::fromTheme(QStringLiteral("folder"))), displayName(root));
            item->setEditable(false);
            item->setData(root, PathRole);
            const bool missing = !QFileInfo(root).isDir();
            item->setData(missing, MissingRole);
            const bool changes = m_hasChanges.value(root, false);
            item->setData(changes && !missing, HasChangesRole);
            QString tooltip = root;
            if (missing) {
                tooltip += QLatin1Char('\n') + i18nc("@info:tooltip", "Folder not found");
            } else if (changes) {
                tooltip += QLatin1Char('\n') + i18nc("@info:tooltip", "Has pending changes or commits not sent");
            }
            item->setToolTip(tooltip);
            group->appendRow(item);
        }
        m_model->appendRow(group);
    };
    addGroup(i18nc("@title group of repositories", "Pinned"), m_list->pinned());
    addGroup(i18nc("@title group of repositories", "Recent"), m_list->recent());
    m_view->expandAll();
}

QStandardItem *RepositoryPanel::itemFor(const QString &root) const
{
    for (int group = 0; group < m_model->rowCount(); ++group) {
        QStandardItem *groupItem = m_model->item(group);
        for (int row = 0; row < groupItem->rowCount(); ++row) {
            if (groupItem->child(row)->data(PathRole).toString() == root) {
                return groupItem->child(row);
            }
        }
    }
    return nullptr;
}

void RepositoryPanel::setRepositoryState(const QString &root, bool hasChanges)
{
    m_hasChanges.insert(root, hasChanges);
    if (QStandardItem *item = itemFor(root)) {
        item->setData(hasChanges, HasChangesRole);
        QString tooltip = root;
        if (hasChanges) {
            tooltip += QLatin1Char('\n') + i18nc("@info:tooltip", "Has pending changes or commits not sent");
        }
        item->setToolTip(tooltip);
    }
}

bool RepositoryPanel::hasChanges(const RepositoryStatus &status)
{
    for (const StatusEntry &entry : status.entries) {
        if (!entry.isIgnored()) {
            return true;
        }
    }
    return status.branch.hasAheadBehind && status.branch.ahead > 0;
}

void RepositoryPanel::itemClicked(const QModelIndex &index)
{
    const QString root = index.data(PathRole).toString();
    if (root.isEmpty()) {
        return;
    }
    if (!QFileInfo(root).isDir()) {
        const auto answer = KMessageBox::questionTwoActions(this,
                                                            i18nc("@info", "The folder %1 does not exist anymore. Remove it from the list?", root),
                                                            i18nc("@title:window", "Folder Not Found"),
                                                            KGuiItem(i18nc("@action:button", "Remove from List"), QStringLiteral("list-remove")),
                                                            KStandardGuiItem::cancel());
        if (answer == KMessageBox::PrimaryAction) {
            m_list->remove(root);
        }
        return;
    }
    Q_EMIT repositoryActivated(root);
}

void RepositoryPanel::showContextMenu(const QPoint &position)
{
    const QString root = m_view->indexAt(position).data(PathRole).toString();
    if (root.isEmpty()) {
        return;
    }
    QMenu menu(this);
    QAction *openTab = menu.addAction(QIcon::fromTheme(QStringLiteral("tab-new")), i18nc("@action:inmenu", "Open in New Tab"));
    openTab->setEnabled(QFileInfo(root).isDir());
    QAction *pin = m_list->isPinned(root) ? menu.addAction(QIcon::fromTheme(QStringLiteral("window-unpin")), i18nc("@action:inmenu", "Unpin"))
                                          : menu.addAction(QIcon::fromTheme(QStringLiteral("window-pin")), i18nc("@action:inmenu", "Pin"));
    QAction *remove = menu.addAction(QIcon::fromTheme(QStringLiteral("list-remove")), i18nc("@action:inmenu", "Remove from List"));

    QAction *chosen = menu.exec(m_view->viewport()->mapToGlobal(position));
    if (chosen == openTab) {
        Q_EMIT openInNewTabRequested(root);
    } else if (chosen == pin) {
        m_list->isPinned(root) ? m_list->unpin(root) : m_list->pin(root);
    } else if (chosen == remove) {
        m_list->remove(root);
    }
}

void RepositoryPanel::findRepositories()
{
    RepositoryScanDialog dialog(m_list, this);
    dialog.exec();
}

void RepositoryPanel::checkForChanges()
{
    if (m_checking) {
        return;
    }
    m_checkQueue.clear();
    for (const QString &root : m_list->pinned() + m_list->recent()) {
        if (QFileInfo(root).isDir()) {
            m_checkQueue.append(root);
        }
    }
    m_checking = true;
    m_checkButton->setEnabled(false);
    checkNext();
}

bool RepositoryPanel::isChecking() const
{
    return m_checking;
}

void RepositoryPanel::checkNext()
{
    if (m_checkQueue.isEmpty() || !m_runner) {
        m_checking = false;
        m_checkButton->setEnabled(true);
        return;
    }
    // One repository at a time, automatic and without the ignored files.
    const QString root = m_checkQueue.takeFirst();
    StatusOperation::Options options;
    options.includeIgnored = false;
    GitJob *job = m_runner->run(root, StatusOperation::command(options));
    connect(job, &GitJob::finished, this, [this, root](GitJob *finished) {
        checkFinished(root, finished);
    });
}

void RepositoryPanel::checkFinished(const QString &root, GitJob *job)
{
    const RepositoryStatus status = StatusOperation::parse(job->lastResult());
    if (status.valid) {
        setRepositoryState(root, hasChanges(status));
    }
    checkNext();
}

QStringList RepositoryPanel::shownRepositories() const
{
    QStringList roots;
    for (int group = 0; group < m_model->rowCount(); ++group) {
        const QStandardItem *groupItem = m_model->item(group);
        for (int row = 0; row < groupItem->rowCount(); ++row) {
            roots.append(groupItem->child(row)->data(PathRole).toString());
        }
    }
    return roots;
}

bool RepositoryPanel::hasChangesShown(const QString &root) const
{
    const QStandardItem *item = itemFor(root);
    return item && item->data(HasChangesRole).toBool();
}

} // namespace Waypoint
