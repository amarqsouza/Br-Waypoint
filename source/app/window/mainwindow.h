#pragma once

#include "i18n/translationcatalog.h"

#include <KXmlGuiWindow>

#include <QUrl>

#include <memory>

class KFilePlacesModel;
class KFilePlacesView;
class KMessageWidget;
class QAction;
class QSplitter;
class QTabWidget;

namespace Waypoint
{

class CommandLogPanel;
class FolderView;
class GitRunner;
class ReviewGate;
class RepositoryList;
class RepositoryPanel;

/**
 * Main window (specs.md, seção 6.1): KDE places and repositories on the
 * side, the folder views in tabs, each tab free to be in a different
 * repository. At start it checks that Git is installed (seção 5.2).
 */
class MainWindow : public KXmlGuiWindow
{
    Q_OBJECT

public:
    MainWindow(const QUrl &startUrl, const TranslationCatalogResult &translations, QWidget *parent = nullptr);
    ~MainWindow() override;

    int tabCount() const;
    int currentTabIndex() const;
    QUrl currentUrl() const;

    void openTab(const QUrl &url);
    /** Closes the tab at @p index. The last remaining tab is never closed. */
    void closeTab(int index);

    /// Opens "Enviar" for the repository of the current tab (specs.md, seção 7.3).
    void openSendDialog();
    /// `br-waypoint --send`: opens "Enviar" as soon as the start folder is known (seção 5.4).
    void requestSendDialog();
    /// "Receber" (seção 7.4).
    void openReceiveDialog();
    /// The conflicts screen of the current repository (seção 7.4).
    void openConflicts();
    /// History of the repository, or of a file or folder (seção 7.5).
    void openHistory(const QString &repositoryRoot, const QString &relativePath = QString(), bool isFile = false);
    /// "Conectar a um servidor" (seção 7.2.4), or "Trocar o endereço do servidor" when it has one.
    void openConnectWizard(const QString &repositoryRoot, bool changeAddress = false);
    /// "Identidades e conexão" (seção 8).
    void openIdentities(int tab = 0);
    /// The first-use assistant when Git does not know the user's name and e-mail (seção 8.1).
    void checkFirstUse();

    /// For the tests.
    FolderView *currentFolderView() const;
    RepositoryPanel *repositoryPanel() const;
    RepositoryList *repositoryList() const;
    GitRunner *gitRunner() const;
    bool isGitMessageVisible() const;
    CommandLogPanel *commandLogPanel() const;
    /// "Ver comando" on or off (P7).
    void setShowCommands(bool show);
    bool showsCommands() const;
    /// "Abrir terminal aqui" in the folder of the current tab (seção 7.9).
    void openTerminalHere();

protected:
    bool event(QEvent *event) override;

private:
    void setupActions();
    void showLanguageDialog();
    void currentTabChanged();
    void viewUrlChanged(FolderView *view);
    void goBack();
    void goForward();
    void goUp();
    void goHome();
    void reload();
    void checkGit();
    void undoLastCommit();
    void updateRepositoryActions();
    void applyGitTerms();

    FolderView *currentView() const;

    TranslationCatalogResult m_translations;
    GitRunner *m_runner = nullptr;
    RepositoryList *m_repositories = nullptr;
    KFilePlacesModel *m_placesModel = nullptr;
    QSplitter *m_vertical = nullptr;
    QSplitter *m_splitter = nullptr;
    CommandLogPanel *m_logPanel = nullptr;
    std::unique_ptr<ReviewGate> m_reviewGate;
    QAction *m_showCommandsAction = nullptr;
    QAction *m_commandLogAction = nullptr;
    QAction *m_terminalAction = nullptr;
    QAction *m_advancedAction = nullptr;
    QAction *m_trustFiltersAction = nullptr;
    QSplitter *m_sidebar = nullptr;
    KFilePlacesView *m_places = nullptr;
    RepositoryPanel *m_repositoryPanel = nullptr;
    KMessageWidget *m_gitMessage = nullptr;
    QTabWidget *m_tabs = nullptr;
    QAction *m_sendAction = nullptr;
    QAction *m_undoCommitAction = nullptr;
    QAction *m_receiveAction = nullptr;
    QAction *m_historyAction = nullptr;
    QAction *m_conflictsAction = nullptr;
    QAction *m_initializeAction = nullptr;
    QAction *m_cloneAction = nullptr;
    QAction *m_connectAction = nullptr;
    QAction *m_changeServerAction = nullptr;
    bool m_sendRequested = false;
};

} // namespace Waypoint
