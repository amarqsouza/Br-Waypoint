#pragma once

#include "operations/conflicts.h"
#include "operations/externaltools.h"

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
 * The minimal conflicts screen of version 1 (specs.md, seção 7.4): each file
 * in conflict with "Abrir na ferramenta de mesclagem" and "Marcar como
 * resolvido" (or, for a removal or a symbolic link, "Manter o arquivo" and
 * "Remover o arquivo"); then "Concluir mesclagem" or "Cancelar mesclagem".
 */
class ConflictsDialog : public QDialog
{
    Q_OBJECT

public:
    ConflictsDialog(GitRunner *runner, const QString &repositoryRoot, QWidget *parent = nullptr);

    void reload();
    void openInMergeTool();
    void markResolved();
    void keepFile();
    void removeFile();
    void finishMerge();
    /// @p confirmed skips the question (for the tests).
    void abortMerge(bool confirmed = false);

    bool isBusy() const;
    /// A rebase (advanced mode) is what waits, not a merge.
    bool isRebase() const;
    QStringList conflictedPaths() const;
    bool canFinish() const;
    QString messageText() const;
    void selectPath(const QString &path);

Q_SIGNALS:
    void repositoryChanged();

private:
    void loaded(GitJob *job);
    void runOnSelected(const GitCommand &command, const QString &doneText);
    void updateButtons();
    const ConflictEntry *selected() const;
    static QString describe(const ConflictEntry &conflict, bool rebase = false);

    GitRunner *m_runner;
    QString m_root;
    QList<ConflictEntry> m_conflicts;
    ExternalTools::Configured m_tools;
    bool m_busy = false;
    bool m_merging = true;
    /// A rebase (advanced mode) instead of a merge: "ours" is the server then.
    bool m_rebase = false;
    QString m_gitDir;
    QLabel *m_intro = nullptr;

    KMessageWidget *m_message = nullptr;
    QLabel *m_summary = nullptr;
    QTreeWidget *m_list = nullptr;
    QPushButton *m_toolButton = nullptr;
    QPushButton *m_resolvedButton = nullptr;
    QPushButton *m_keepButton = nullptr;
    QPushButton *m_removeButton = nullptr;
    QPushButton *m_finishButton = nullptr;
    QPushButton *m_abortButton = nullptr;
};

} // namespace Waypoint
