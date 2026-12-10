#pragma once

#include <QAbstractTableModel>
#include <QSortFilterProxyModel>
#include <QWidget>

class QCheckBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QToolButton;
class QTreeView;

namespace Waypoint
{

/** The entries of CommandLog as a table: time, folder, command, result. */
class CommandLogModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column {
        TimeColumn,
        FolderColumn,
        CommandColumn,
        ResultColumn,
        ColumnCount,
    };
    enum Role {
        AutomaticRole = Qt::UserRole + 1,
        IndexRole,
    };

    explicit CommandLogModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

    /// "0", "128", "canceled", "did not start".
    static QString resultText(int row);

private:
    int m_rows = 0;
};

/** Shows the user's commands only, or also the automatic ones. */
class CommandLogFilter : public QSortFilterProxyModel
{
    Q_OBJECT

public:
    using QSortFilterProxyModel::QSortFilterProxyModel;
    void setShowAutomatic(bool show);

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    bool m_showAutomatic = false;
};

/**
 * "Registro de comandos" (specs.md, P7 e seção 7.9): a collapsible panel at
 * the bottom of the window with every command of the session and its exit
 * code; the whole output of a command shows when it is selected.
 */
class CommandLogPanel : public QWidget
{
    Q_OBJECT

public:
    explicit CommandLogPanel(QWidget *parent = nullptr);

    bool isExpanded() const;
    void setExpanded(bool expanded);
    void setShowAutomatic(bool show);
    /// For the tests: rows shown, and the details of the selected one.
    int visibleRows() const;
    void selectRow(int row);
    QString detailsText() const;

Q_SIGNALS:
    void expandedChanged(bool expanded);

private:
    void updateHeader();
    void showDetails();
    void rowsAdded();

    CommandLogModel *m_model = nullptr;
    CommandLogFilter *m_filter = nullptr;
    QToolButton *m_header = nullptr;
    QWidget *m_body = nullptr;
    QTreeView *m_view = nullptr;
    QPlainTextEdit *m_details = nullptr;
    QCheckBox *m_automatic = nullptr;
    QPushButton *m_copy = nullptr;
    bool m_expanded = false;
};

} // namespace Waypoint
