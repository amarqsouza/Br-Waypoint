#pragma once

#include "parsers/statusparser.h"
#include "repo/repocontext.h"

#include <QWidget>

class KMessageWidget;
class QAction;
class QLabel;
class QToolButton;

namespace Waypoint
{

/** What the context bar offers to do with the folder (specs.md, seção 7.2). */
struct ContextOffers {
    /// "Iniciar repositório aqui": a local folder outside any repository, not a protected one.
    bool initialize = false;
    /// "Clonar aqui": a local folder outside any repository.
    bool clone = false;
    /// "Conectar a um servidor": a repository without any server.
    bool connect = false;
};

/**
 * The bar above the folder view (specs.md, seção 6.1): repository, branch
 * and a summary of the state; or why Git functions are off in this folder
 * (seção 7.1).
 */
class ContextBar : public QWidget
{
    Q_OBJECT

public:
    using Offers = ContextOffers;

    explicit ContextBar(QWidget *parent = nullptr);

    /**
     * @param status the state of the files, or nullptr while it is not known.
     * @param pendingChanges changed files, not counting ignored ones.
     * @param statusFailed the state could not be read.
     * @param mergeInProgress a merge waits to be finished or canceled.
     */
    void showContext(const RepoContext &context,
                     const RepositoryStatus *status,
                     int pendingChanges,
                     bool statusFailed,
                     bool mergeInProgress = false,
                     const Offers &offers = Offers(),
                     bool rebaseInProgress = false);

    /// Advanced mode (seção 6.4): Git's terms and the upstream show too.
    void setAdvancedMode(bool advanced);
    /// The repository's own filters, and whether the user trusts them (seção 16, item 14).
    void setRepositoryFilters(const QStringList &filters, bool trusted);

    /// For the tests.
    QString titleText() const;
    QString detailText() const;
    QString messageText() const;
    bool isMessageVisible() const;
    bool isTrustOffered() const;
    bool isInitializeOffered() const;
    bool isCloneOffered() const;
    bool isConnectOffered() const;
    bool isTrustFiltersOffered() const;

Q_SIGNALS:
    /// The user wants to trust a repository owned by another user.
    void trustRequested(const QString &path);
    /// A merge is in progress and the user wants the conflicts screen (seção 9).
    void conflictsRequested();
    void initializeRequested();
    void cloneRequested();
    void connectRequested();
    /// "Confiar nos filtros deste repositório" (seção 16, item 14).
    void trustFiltersRequested();

private:
    void showMessage(int type, const QString &text, const QString &details = QString());
    void hideMessage();

    QLabel *m_icon = nullptr;
    QLabel *m_title = nullptr;
    QLabel *m_detail = nullptr;
    KMessageWidget *m_message = nullptr;
    QAction *m_trust = nullptr;
    QAction *m_conflicts = nullptr;
    QToolButton *m_initializeButton = nullptr;
    QToolButton *m_cloneButton = nullptr;
    QToolButton *m_connectButton = nullptr;
    QString m_dubiousPath;
    bool m_advanced = false;
    QStringList m_filters;
    bool m_filtersTrusted = false;
    QAction *m_trustFilters = nullptr;
};

} // namespace Waypoint
