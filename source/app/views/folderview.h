#pragma once

#include <QUrl>
#include <QWidget>

class KDirOperator;
class KFileItem;
class KFilePlacesModel;
class KUrlNavigator;

namespace Waypoint
{

class ContextBar;
class FileActions;
class FolderContext;
class GitRunner;

/**
 * One tab of the central area (specs.md, seção 6.1): the context bar, a
 * location bar (KUrlNavigator) and the KDE folder view (KDirOperator) with
 * the Git state of each file. Each tab may be in a different repository.
 */
class FolderView : public QWidget
{
    Q_OBJECT

public:
    FolderView(GitRunner *runner, KFilePlacesModel *places, const QUrl &url, QWidget *parent = nullptr);
    ~FolderView() override;

    QUrl url() const;
    void setUrl(const QUrl &url);

    void goBack();
    void goForward();
    void goUp();
    void goHome();
    /// Reads the folder and its Git state again ("quando o usuário pede").
    void reload();
    /// Reads the Git state again if it is not fresh (tab or window switch).
    void refreshStatusIfStale();

    /// "Iniciar repositório aqui" (specs.md, seção 7.2.1), with its checks.
    void initializeHere();
    /// "Clonar aqui" (seção 7.2.2).
    void cloneHere();
    /// Trusts the filters of the repository, after a confirmation; @p confirmed skips it.
    bool trustFilters(bool confirmed = false);
    /// Stops trusting them: the automatic status neutralizes them again.
    void stopTrustingFilters();
    /// The local folder shown, or an empty string.
    QString localFolder() const;

    KDirOperator *dirOperator() const;
    FolderContext *folderContext() const;
    ContextBar *contextBar() const;
    FileActions *fileActions() const;

Q_SIGNALS:
    void urlChanged(const QUrl &url);
    /// The tab entered a repository: it goes to the recent ones.
    void repositoryEntered(const QString &root);
    /// The state of a repository was read: for ● in the side panel.
    void repositoryStateKnown(const QString &root, bool hasChanges);
    /// The context or the state changed: the window updates its actions.
    void stateChanged();
    /// "Histórico deste arquivo" (seção 6.2); an empty path is the whole repository.
    void historyRequested(const QString &repositoryRoot, const QString &relativePath, bool isFile);
    /// The conflicts screen, from the context bar (seção 9).
    void conflictsRequested();
    /// "Conectar a um servidor" for this repository (seção 7.2.4).
    void connectRequested(const QString &repositoryRoot);
    /// "Abrir Identidades e conexão" (seção 9).
    void identitiesRequested();

private:
    void openFile(const KFileItem &item);
    void navigatorUrlChanged(const QUrl &url);
    void operatorUrlEntered(const QUrl &url);
    void contextChanged();
    void statusChanged();
    void updateContextBar();
    void trustRepository(const QString &path);

    GitRunner *m_runner;
    FolderContext *m_context = nullptr;
    ContextBar *m_contextBar = nullptr;
    KUrlNavigator *m_navigator = nullptr;
    KDirOperator *m_operator = nullptr;
    FileActions *m_fileActions = nullptr;
    QString m_lastRoot;
};

} // namespace Waypoint
