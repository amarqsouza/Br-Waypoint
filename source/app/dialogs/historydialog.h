#pragma once

#include "operations/externaltools.h"
#include "operations/history.h"

#include <QDialog>

class KMessageWidget;
class QLabel;
class QPushButton;
class QTreeWidget;

namespace Waypoint
{

class GitJob;
class GitRunner;

/**
 * History (specs.md, seção 7.5), of the repository or of one file or folder:
 * commits with description, author, date and number of files, loaded in
 * pages. Selecting a commit lists its files, with "Comparar" (seção 7.6) and
 * "Restaurar esta versão do arquivo" (seção 7.7).
 */
class HistoryDialog : public QDialog
{
    Q_OBJECT

public:
    /// @p relativePath empty: the whole repository.
    HistoryDialog(GitRunner *runner, const QString &repositoryRoot, const QString &relativePath = QString(), bool isFile = false, QWidget *parent = nullptr);

    void loadMore();
    void compareSelected();
    /// @p confirmed skips the question (for the tests).
    void restoreSelected(bool confirmed = false);

    bool isBusy() const;
    int commitCount() const;
    bool canLoadMore() const;
    void selectCommit(int row);
    QStringList selectedCommitFiles() const;
    QString messageText() const;

Q_SIGNALS:
    void repositoryChanged();

private:
    void pageLoaded(GitJob *job);
    void commitSelected();
    const CommitFile *selectedFile() const;
    const HistoryEntry *selectedEntry() const;
    void restore(const HistoryEntry &entry, const CommitFile &file);
    void restoreAfterReview(const QStringList &toTrash, const QString &source, const QString &target, const QString &absoluteTarget, const CommitFile &file);
    void showFailure(GitJob *job);

    GitRunner *m_runner;
    QString m_root;
    QString m_path;
    bool m_isFile;
    QList<HistoryEntry> m_entries;
    ExternalTools::Configured m_tools;
    bool m_toolsKnown = false;
    bool m_busy = false;
    bool m_more = true;

    KMessageWidget *m_message = nullptr;
    QTreeWidget *m_commits = nullptr;
    QPushButton *m_moreButton = nullptr;
    QLabel *m_details = nullptr;
    QTreeWidget *m_files = nullptr;
    QPushButton *m_compareButton = nullptr;
    QPushButton *m_restoreButton = nullptr;
};

} // namespace Waypoint
