#include "commandlogpanel.h"

#include "runner/commandlog.h"

#include <KLocalizedString>

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QLocale>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSplitter>
#include <QToolButton>
#include <QTreeView>
#include <QVBoxLayout>

namespace Waypoint
{

// ------------------------------------------------------------- the model

CommandLogModel::CommandLogModel(QObject *parent)
    : QAbstractTableModel(parent)
    , m_rows(CommandLog::instance()->count())
{
    CommandLog *log = CommandLog::instance();
    connect(log, &CommandLog::entryAdded, this, [this] {
        beginInsertRows(QModelIndex(), m_rows, m_rows);
        ++m_rows;
        endInsertRows();
    });
    connect(log, &CommandLog::entriesRemoved, this, [this](int count) {
        beginRemoveRows(QModelIndex(), 0, count - 1);
        m_rows -= count;
        endRemoveRows();
    });
    connect(log, &CommandLog::cleared, this, [this] {
        beginResetModel();
        m_rows = 0;
        endResetModel();
    });
}

int CommandLogModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_rows;
}

int CommandLogModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QString CommandLogModel::resultText(int row)
{
    const CommandLogEntry entry = CommandLog::instance()->entry(row);
    if (entry.canceled) {
        return i18nc("@item command result", "canceled");
    }
    if (!entry.started) {
        return i18nc("@item command result", "did not start");
    }
    return QString::number(entry.exitCode);
}

QVariant CommandLogModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows) {
        return {};
    }
    const CommandLogEntry entry = CommandLog::instance()->entry(index.row());
    if (role == AutomaticRole) {
        return entry.automatic;
    }
    if (role == IndexRole) {
        return index.row();
    }
    switch (index.column()) {
    case TimeColumn:
        if (role == Qt::DisplayRole) {
            return QLocale().toString(entry.time.time(), QLocale::ShortFormat);
        }
        if (role == Qt::ToolTipRole) {
            return QLocale().toString(entry.time, QLocale::LongFormat);
        }
        break;
    case FolderColumn:
        if (role == Qt::DisplayRole) {
            return entry.folder.isEmpty() ? QString() : QFileInfo(entry.folder).fileName();
        }
        if (role == Qt::ToolTipRole) {
            return entry.folder;
        }
        break;
    case CommandColumn:
        if (role == Qt::DisplayRole || role == Qt::ToolTipRole) {
            return entry.commandLine;
        }
        if (role == Qt::DecorationRole && entry.automatic) {
            return QIcon::fromTheme(QStringLiteral("system-run"));
        }
        break;
    case ResultColumn:
        if (role == Qt::DisplayRole) {
            return resultText(index.row());
        }
        if (role == Qt::DecorationRole) {
            // Icons, not colors: they follow the theme (seção 6.5).
            if (entry.canceled) {
                return QIcon::fromTheme(QStringLiteral("dialog-cancel"));
            }
            return QIcon::fromTheme(entry.ok ? QStringLiteral("dialog-ok-apply") : QStringLiteral("dialog-error"));
        }
        break;
    default:
        break;
    }
    return {};
}

QVariant CommandLogModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) {
        return {};
    }
    switch (section) {
    case TimeColumn:
        return i18nc("@title:column", "Time");
    case FolderColumn:
        return i18nc("@title:column", "Folder");
    case CommandColumn:
        return i18nc("@title:column", "Command");
    case ResultColumn:
        return i18nc("@title:column exit code of a command", "Result");
    default:
        return {};
    }
}

void CommandLogFilter::setShowAutomatic(bool show)
{
    if (m_showAutomatic == show) {
        return;
    }
    m_showAutomatic = show;
    invalidateRowsFilter(); // Qt 6.8, the version of trixie
}

bool CommandLogFilter::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const
{
    if (m_showAutomatic) {
        return true;
    }
    const QModelIndex index = sourceModel()->index(sourceRow, 0, sourceParent);
    return !index.data(CommandLogModel::AutomaticRole).toBool();
}

// ------------------------------------------------------------- the panel

CommandLogPanel::CommandLogPanel(QWidget *parent)
    : QWidget(parent)
    , m_model(new CommandLogModel(this))
    , m_filter(new CommandLogFilter(this))
{
    m_filter->setSourceModel(m_model);

    m_header = new QToolButton(this);
    m_header->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_header->setAutoRaise(true);
    m_header->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_header, &QToolButton::clicked, this, [this] {
        setExpanded(!m_expanded);
    });

    m_body = new QWidget(this);
    m_view = new QTreeView(m_body);
    m_view->setModel(m_filter);
    m_view->setRootIsDecorated(false);
    m_view->setUniformRowHeights(true);
    m_view->setAlternatingRowColors(true);
    m_view->setSelectionMode(QAbstractItemView::SingleSelection);
    m_view->header()->setSectionResizeMode(CommandLogModel::CommandColumn, QHeaderView::Stretch);
    m_view->header()->setSectionResizeMode(CommandLogModel::TimeColumn, QHeaderView::ResizeToContents);
    m_view->header()->setSectionResizeMode(CommandLogModel::ResultColumn, QHeaderView::ResizeToContents);
    m_view->header()->setStretchLastSection(false);
    connect(m_view->selectionModel(), &QItemSelectionModel::currentRowChanged, this, &CommandLogPanel::showDetails);

    m_details = new QPlainTextEdit(m_body);
    m_details->setReadOnly(true);
    m_details->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_details->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_details->setPlaceholderText(i18nc("@info:placeholder", "Select a command to see its whole output."));

    auto *splitter = new QSplitter(Qt::Horizontal, m_body);
    splitter->addWidget(m_view);
    splitter->addWidget(m_details);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);

    m_automatic = new QCheckBox(i18nc("@option:check", "Also the automatic commands"), m_body);
    m_automatic->setToolTip(i18nc("@info:tooltip", "Commands that Br Waypoint runs on its own, such as reading the state of the files"));
    connect(m_automatic, &QCheckBox::toggled, this, &CommandLogPanel::setShowAutomatic);
    m_copy = new QPushButton(QIcon::fromTheme(QStringLiteral("edit-copy")), i18nc("@action:button", "Copy Command"), m_body);
    m_copy->setEnabled(false);
    connect(m_copy, &QPushButton::clicked, this, [this] {
        const QModelIndex current = m_view->currentIndex();
        if (current.isValid()) {
            const int row = current.data(CommandLogModel::IndexRole).toInt();
            QApplication::clipboard()->setText(CommandLog::instance()->entry(row).commandLine);
        }
    });
    auto *clear = new QPushButton(QIcon::fromTheme(QStringLiteral("edit-clear-history")), i18nc("@action:button", "Clear"), m_body);
    connect(clear, &QPushButton::clicked, this, [] {
        CommandLog::instance()->clear();
    });

    auto *controls = new QHBoxLayout;
    controls->addWidget(m_automatic);
    controls->addStretch();
    controls->addWidget(m_copy);
    controls->addWidget(clear);

    auto *bodyLayout = new QVBoxLayout(m_body);
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->addLayout(controls);
    bodyLayout->addWidget(splitter, 1);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_header);
    layout->addWidget(m_body, 1);

    connect(m_filter, &QAbstractItemModel::rowsInserted, this, &CommandLogPanel::rowsAdded);
    connect(m_filter, &QAbstractItemModel::rowsRemoved, this, &CommandLogPanel::updateHeader);
    connect(m_filter, &QAbstractItemModel::modelReset, this, &CommandLogPanel::updateHeader);
    m_body->hide();
    updateHeader();
}

bool CommandLogPanel::isExpanded() const
{
    return m_expanded;
}

void CommandLogPanel::setExpanded(bool expanded)
{
    if (m_expanded == expanded) {
        return;
    }
    m_expanded = expanded;
    m_body->setVisible(expanded);
    // Collapsed, only the header line takes room.
    setMaximumHeight(expanded ? QWIDGETSIZE_MAX : m_header->sizeHint().height());
    if (expanded) {
        m_view->scrollToBottom();
    }
    updateHeader();
    Q_EMIT expandedChanged(expanded);
}

void CommandLogPanel::setShowAutomatic(bool show)
{
    if (m_automatic->isChecked() != show) {
        m_automatic->setChecked(show);
        return; // toggled() comes back here
    }
    m_filter->setShowAutomatic(show);
    updateHeader();
}

void CommandLogPanel::updateHeader()
{
    m_header->setIcon(QIcon::fromTheme(m_expanded ? QStringLiteral("arrow-down") : QStringLiteral("arrow-right")));
    const int count = m_filter->rowCount();
    m_header->setText(count == 0 ? i18nc("@action:button", "Command Log")
                                 : i18ncp("@action:button", "Command Log (%1 command)", "Command Log (%1 commands)", count));
    if (!m_expanded) {
        setMaximumHeight(m_header->sizeHint().height());
    }
}

void CommandLogPanel::rowsAdded()
{
    // Follows the new commands, unless the user scrolled up to read.
    QScrollBar *bar = m_view->verticalScrollBar();
    const bool atBottom = bar->value() >= bar->maximum() - 2;
    updateHeader();
    if (atBottom) {
        m_view->scrollToBottom();
    }
}

void CommandLogPanel::showDetails()
{
    const QModelIndex current = m_view->currentIndex();
    m_copy->setEnabled(current.isValid());
    if (!current.isValid()) {
        m_details->clear();
        return;
    }
    const int row = current.data(CommandLogModel::IndexRole).toInt();
    const CommandLogEntry entry = CommandLog::instance()->entry(row);
    QStringList lines;
    lines << QStringLiteral("$ ") + entry.commandLine;
    if (entry.executedLine != entry.commandLine && !entry.executedLine.isEmpty()) {
        lines << i18nc("@info command as really run, with safety options", "Run as: %1", entry.executedLine);
    }
    if (!entry.folder.isEmpty()) {
        lines << i18nc("@info", "Folder: %1", entry.folder);
    }
    if (entry.inputBytes > 0) {
        lines << i18ncp("@info", "Standard input: %1 byte", "Standard input: %1 bytes", static_cast<int>(entry.inputBytes));
    }
    lines << i18nc("@info", "Exit code: %1", CommandLogModel::resultText(row));
    if (!entry.output.isEmpty()) {
        lines << QString() << entry.output;
    }
    m_details->setPlainText(lines.join(QLatin1Char('\n')));
}

int CommandLogPanel::visibleRows() const
{
    return m_filter->rowCount();
}

void CommandLogPanel::selectRow(int row)
{
    m_view->setCurrentIndex(m_filter->index(row, 0));
}

QString CommandLogPanel::detailsText() const
{
    return m_details->toPlainText();
}

} // namespace Waypoint
