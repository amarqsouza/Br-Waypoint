#include "mainwindow.h"

#include "auth/identities.h"
#include "dialogs/commandreviewdialog.h"
#include "dialogs/conflictsdialog.h"
#include "dialogs/connectwizard.h"
#include "dialogs/firstusedialog.h"
#include "dialogs/identitiesdialog.h"
#include "dialogs/historydialog.h"
#include "dialogs/receivedialog.h"
#include "dialogs/senddialog.h"
#include "dialogs/undocommit.h"
#include "i18n/languagedialog.h"
#include "runner/gitrunner.h"
#include "runner/gitversion.h"
#include "sidebar/repositorylist.h"
#include "sidebar/repositorypanel.h"
#include "views/foldercontext.h"
#include "views/folderview.h"
#include "window/advancedmode.h"
#include "window/commandlogpanel.h"
#include "window/filtertrust.h"
#include "window/terminal.h"

#include <KActionCollection>
#include <KActionMenu>
#include <KColorSchemeManager>
#include <KColorSchemeMenu>
#include <KConfigGroup>
#include <KFilePlacesModel>
#include <KFilePlacesView>
#include <KLocalizedString>
#include <KMessageBox>
#include <KMessageWidget>
#include <KSharedConfig>
#include <KStandardAction>
#include <KToggleAction>

#include <QAction>
#include <QApplication>
#include <QEvent>
#include <QIcon>
#include <QPointer>
#include <QSize>
#include <QSplitter>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace Waypoint
{

namespace
{
KConfigGroup windowConfig()
{
    return KSharedConfig::openConfig()->group(QStringLiteral("MainWindow"));
}

/** Folder name shown in the tab and in the window title. */
QString folderTitle(const QUrl &url)
{
    QString name = url.adjusted(QUrl::StripTrailingSlash).fileName();
    if (name.isEmpty()) {
        name = url.toDisplayString(QUrl::PreferLocalFile);
    }
    return name;
}

/** QTabWidget reads '&' as a mnemonic marker; folder names may contain it. */
QString escapeMnemonic(QString text)
{
    return text.replace(QLatin1Char('&'), QStringLiteral("&&"));
}
} // namespace

MainWindow::MainWindow(const QUrl &startUrl, const TranslationCatalogResult &translations, QWidget *parent)
    : KXmlGuiWindow(parent)
    , m_translations(translations)
    , m_placesModel(new KFilePlacesModel(this))
{
    // Fixed component name: the menus come from :/kxmlgui5/br-waypoint/, also in the tests.
    setComponentName(QStringLiteral("br-waypoint"), QStringLiteral("Br Waypoint"));

    m_runner = new GitRunner(this);
    // Repositories whose own filters the user trusts (seção 16, item 14).
    FilterTrust::instance()->follow(m_runner);
    m_repositories = new RepositoryList(this);

    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_splitter->setChildrenCollapsible(false);

    // Side bar: the KDE places, then the repositories (specs.md, seção 6.1).
    m_sidebar = new QSplitter(Qt::Vertical, m_splitter);
    m_sidebar->setChildrenCollapsible(false);
    m_places = new KFilePlacesView(m_sidebar);
    m_places->setModel(m_placesModel);
    m_repositoryPanel = new RepositoryPanel(m_repositories, m_runner, m_sidebar);
    m_sidebar->addWidget(m_places);
    m_sidebar->addWidget(m_repositoryPanel);
    m_sidebar->setStretchFactor(0, 3);
    m_sidebar->setStretchFactor(1, 2);

    auto *content = new QWidget(m_splitter);
    m_gitMessage = new KMessageWidget(content);
    m_gitMessage->setCloseButtonVisible(false);
    m_gitMessage->setWordWrap(true);
    m_gitMessage->setMessageType(KMessageWidget::Error);
    m_gitMessage->hide();
    m_tabs = new QTabWidget(content);
    m_tabs->setDocumentMode(true);
    m_tabs->setMovable(true);
    auto *contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(0);
    contentLayout->addWidget(m_gitMessage);
    contentLayout->addWidget(m_tabs, 1);

    m_splitter->addWidget(m_sidebar);
    m_splitter->addWidget(content);
    m_splitter->setStretchFactor(1, 1);

    // The command log, collapsible, along the bottom of the window (seção 6.1).
    m_vertical = new QSplitter(Qt::Vertical, this);
    m_vertical->setChildrenCollapsible(false);
    m_logPanel = new CommandLogPanel(m_vertical);
    m_vertical->addWidget(m_splitter);
    m_vertical->addWidget(m_logPanel);
    m_vertical->setStretchFactor(0, 1);
    setCentralWidget(m_vertical);
    m_reviewGate = std::make_unique<ReviewGate>(this);

    connect(m_places, &KFilePlacesView::placeActivated, this, [this](const QUrl &url) {
        if (FolderView *view = currentView()) {
            view->setUrl(url);
        }
    });
    connect(m_repositoryPanel, &RepositoryPanel::repositoryActivated, this, [this](const QString &root) {
        if (FolderView *view = currentView()) {
            view->setUrl(QUrl::fromLocalFile(root));
        }
    });
    connect(m_repositoryPanel, &RepositoryPanel::openInNewTabRequested, this, [this](const QString &root) {
        openTab(QUrl::fromLocalFile(root));
    });
    connect(m_tabs, &QTabWidget::tabCloseRequested, this, &MainWindow::closeTab);
    connect(m_tabs, &QTabWidget::currentChanged, this, &MainWindow::currentTabChanged);

    setupActions();

    auto *newTabButton = new QToolButton(m_tabs);
    newTabButton->setDefaultAction(actionCollection()->action(QStringLiteral("new_tab")));
    newTabButton->setAutoRaise(true);
    m_tabs->setCornerWidget(newTabButton, Qt::TopRightCorner);

    openTab(startUrl);

    setupGUI(QSize(1000, 650), ToolBar | Keys | Save | Create, QStringLiteral("br-waypointui.rc"));
    // Navigation shows only its icon on a toolbar with text, as in Dolphin:
    // the room goes to Enviar, Receber and the switches (seção 6.1).
    for (const char *name : {"go_back", "go_forward", "go_up", "go_home", "new_tab"}) {
        if (QAction *action = actionCollection()->action(QLatin1String(name))) {
            action->setPriority(QAction::LowPriority);
        }
    }
    applyGitTerms();
    updateRepositoryActions();

    // The language is chosen in Settings (specs.md, seção 10.2). KDE's own
    // "Switch Application Language" would be a second, conflicting selector.
    if (QAction *switchLanguage = actionCollection()->action(QStringLiteral("switch_application_language"))) {
        switchLanguage->setVisible(false);
    }

    const KConfigGroup group = windowConfig();
    const QByteArray splitterState = QByteArray::fromBase64(group.readEntry("SplitterState", QByteArray()));
    if (!splitterState.isEmpty()) {
        m_splitter->restoreState(splitterState);
    }
    const QByteArray sidebarState = QByteArray::fromBase64(group.readEntry("SidebarState", QByteArray()));
    if (!sidebarState.isEmpty()) {
        m_sidebar->restoreState(sidebarState);
    }
    m_logPanel->setShowAutomatic(group.readEntry("CommandLogAutomatic", false));
    m_logPanel->setExpanded(group.readEntry("CommandLogExpanded", false));
    const QByteArray logState = QByteArray::fromBase64(group.readEntry("CommandLogSplitterState", QByteArray()));
    if (!logState.isEmpty()) {
        m_vertical->restoreState(logState);
    }
    setShowCommands(group.readEntry("ShowCommands", false));

    checkGit();
}

MainWindow::~MainWindow()
{
    KConfigGroup group = windowConfig();
    group.writeEntry("SplitterState", m_splitter->saveState().toBase64());
    group.writeEntry("SidebarState", m_sidebar->saveState().toBase64());
    group.writeEntry("CommandLogExpanded", m_logPanel->isExpanded());
    group.writeEntry("CommandLogSplitterState", m_vertical->saveState().toBase64());
    group.writeEntry("ShowCommands", showsCommands());
    // No action waits for this window's "Ver comando" any more.
    if (CommandReview::current() == m_reviewGate.get()) {
        CommandReview::setCurrent(nullptr);
    }
}

CommandLogPanel *MainWindow::commandLogPanel() const
{
    return m_logPanel;
}

void MainWindow::setShowCommands(bool show)
{
    m_showCommandsAction->setChecked(show);
    CommandReview::setCurrent(show ? m_reviewGate.get() : nullptr);
}

bool MainWindow::showsCommands() const
{
    return m_showCommandsAction->isChecked();
}

void MainWindow::applyGitTerms()
{
    // seção 6.4: in the advanced mode, Git's own term next to the app's.
    const struct {
        const char *name;
        QString text;
        QString iconText;
        const char *term;
    } actions[] = {
        {"send", i18nc("@action push", "&Send…"), i18nc("@action:intoolbar push", "Send"), "push"},
        {"receive", i18nc("@action pull", "&Receive…"), i18nc("@action:intoolbar pull", "Receive"), "pull"},
        {"history", i18nc("@action", "&History"), QString(), "log"},
        {"undo_commit", i18nc("@action", "&Undo Last Commit"), QString(), "reset --soft"},
        {"conflicts", i18nc("@action", "Resolve &Conflicts…"), QString(), "merge"},
        {"initialize_here", i18nc("@action", "&Initialize Repository Here"), QString(), "init"},
        {"clone_here", i18nc("@action", "C&lone Here…"), QString(), "clone"},
        {"connect_server", i18nc("@action", "Co&nnect to a Server…"), QString(), "remote add"},
        {"change_server", i18nc("@action", "Server &Address…"), QString(), "remote set-url"},
    };
    for (const auto &entry : actions) {
        QAction *action = actionCollection()->action(QLatin1String(entry.name));
        if (!action) {
            continue;
        }
        const QString term = QLatin1String(entry.term);
        action->setText(AdvancedMode::withGitTerm(entry.text, term));
        if (!entry.iconText.isEmpty()) {
            action->setIconText(AdvancedMode::withGitTerm(entry.iconText, term));
        }
    }
}

void MainWindow::openTerminalHere()
{
    if (FolderView *view = currentView()) {
        openTerminal(view->localFolder(), this);
    }
}

void MainWindow::checkGit()
{
    // specs.md, seção 5.2: is there a git, recent enough?
    GitJob *job = m_runner->run(QString(), GitCommand::automatic(gitVersionArguments()));
    connect(job, &GitJob::finished, this, [this](GitJob *finished) {
        const GitResult result = finished->lastResult();
        if (!result.started) {
            m_gitMessage->setText(i18nc("@info",
                                        "Git is not installed, so the Git functions are off; browsing folders still works. "
                                        "Install the package “git” to use them."));
            m_gitMessage->setVisible(true);
            return;
        }
        const QVersionNumber version = parseGitVersion(result.standardOutput);
        if (!isSupportedGitVersion(version)) {
            m_gitMessage->setText(i18nc("@info",
                                        "The installed Git (%1) is too old: Br Waypoint needs version %2 or newer. "
                                        "Update the package “git”.",
                                        version.isNull() ? QString::fromUtf8(result.standardOutput).trimmed() : version.toString(),
                                        minimumGitVersion.toString()));
            m_gitMessage->setVisible(true);
            return;
        }
        m_gitMessage->setVisible(false);
    });
}

bool MainWindow::isGitMessageVisible() const
{
    return !m_gitMessage->isHidden();
}

RepositoryPanel *MainWindow::repositoryPanel() const
{
    return m_repositoryPanel;
}

RepositoryList *MainWindow::repositoryList() const
{
    return m_repositories;
}

GitRunner *MainWindow::gitRunner() const
{
    return m_runner;
}

FolderView *MainWindow::currentFolderView() const
{
    return currentView();
}

bool MainWindow::event(QEvent *event)
{
    // Back to the window: files may have changed in another program.
    if (event->type() == QEvent::WindowActivate) {
        if (FolderView *view = currentView()) {
            view->refreshStatusIfStale();
        }
    }
    return KXmlGuiWindow::event(event);
}

void MainWindow::updateRepositoryActions()
{
    const FolderView *view = currentView();
    const FolderContext *context = view ? view->folderContext() : nullptr;
    const bool repository = context && context->context().isRepository() && context->hasStatus();
    const RepositoryStatus status = repository ? context->status() : RepositoryStatus();
    const bool detached = repository && status.branch.detached;
    const bool merging = repository && context->mergeInProgress();
    const bool ignored = repository && context->context().folderIgnored;

    // Why it is off is told in the tooltip and in the context bar (seção 9).
    // During a merge, "Enviar" opens the conflicts screen instead.
    QString sendReason;
    if (!repository) {
        sendReason = i18nc("@info:tooltip", "Available inside a repository");
    } else if (merging) {
        sendReason.clear();
    } else if (detached) {
        sendReason = i18nc("@info:tooltip", "Go back to a branch to send");
    } else if (ignored) {
        sendReason = i18nc("@info:tooltip", "This folder is ignored by the repository");
    }
    m_sendAction->setEnabled(sendReason.isEmpty());
    m_sendAction->setToolTip(sendReason.isEmpty() ? i18nc("@info:tooltip", "Record the changes and send them to the server") : sendReason);
    m_undoCommitAction->setEnabled(repository && !status.branch.initial && !detached && !merging);
    m_receiveAction->setEnabled(repository && !detached && !merging);
    m_receiveAction->setToolTip(!repository ? i18nc("@info:tooltip", "Available inside a repository")
                                : detached  ? i18nc("@info:tooltip", "Go back to a branch to receive")
                                : merging   ? i18nc("@info:tooltip", "A merge is in progress")
                                            : i18nc("@info:tooltip", "Get the changes that are on the server"));
    m_historyAction->setEnabled(repository && !status.branch.initial);
    m_conflictsAction->setEnabled(merging);

    // seção 7.2: a local folder can get a repository (checked and explained by
    // FolderView); a repository gets a server, or another address for it.
    const bool local = view && !view->localFolder().isEmpty() && context && context->hasContext();
    const RepoContext::Kind kind = context ? context->context().kind : RepoContext::Kind::Outside;
    m_initializeAction->setEnabled(local && (kind == RepoContext::Kind::Outside || kind == RepoContext::Kind::WorkTree));
    m_terminalAction->setEnabled(view && !view->localFolder().isEmpty());
    const bool trusted = repository && FilterTrust::instance()->isTrusted(context->context().root);
    m_trustFiltersAction->setEnabled(repository && (trusted || !context->repositoryFilters().isEmpty()));
    m_trustFiltersAction->setChecked(trusted);
    m_cloneAction->setEnabled(local && (kind == RepoContext::Kind::Outside || kind == RepoContext::Kind::WorkTree));
    const bool serversKnown = repository && context->serversKnown();
    m_connectAction->setEnabled(serversKnown && context->servers().isEmpty() && !merging);
    m_changeServerAction->setEnabled(serversKnown && context->servers().contains(QStringLiteral("origin")));

    if (m_sendRequested && context && context->hasContext() && (!context->context().isRepository() || context->hasStatus() || context->statusFailed())) {
        m_sendRequested = false;
        if (m_sendAction->isEnabled()) {
            openSendDialog();
        } else {
            KMessageBox::information(this, sendReason.isEmpty() ? i18nc("@info", "This folder is not in a repository.") : sendReason);
        }
    }
}

void MainWindow::requestSendDialog()
{
    m_sendRequested = true;
    updateRepositoryActions();
}

void MainWindow::openSendDialog()
{
    FolderView *view = currentView();
    if (!view || !m_sendAction->isEnabled()) {
        return;
    }
    if (view->folderContext()->mergeInProgress()) {
        // seção 9: a merge in progress opens the conflicts screen.
        openConflicts();
        return;
    }
    QPointer<FolderView> target(view);
    auto *dialog = new SendDialog(m_runner, view->folderContext()->context().root, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &SendDialog::repositoryChanged, this, [target] {
        if (target) {
            target->folderContext()->refresh();
        }
    });
    connect(dialog, &SendDialog::conflictsRequested, this, &MainWindow::openConflicts, Qt::QueuedConnection);
    const QString root = view->folderContext()->context().root;
    connect(dialog, &SendDialog::connectRequested, this, [this, root] {
        openConnectWizard(root);
    }, Qt::QueuedConnection);
    connect(dialog, &SendDialog::identitiesRequested, this, [this] {
        openIdentities();
    });
    dialog->resize(dialog->sizeHint().expandedTo(QSize(640, 520)));
    dialog->open();
}

void MainWindow::openReceiveDialog()
{
    FolderView *view = currentView();
    if (!view || !m_receiveAction->isEnabled()) {
        return;
    }
    QPointer<FolderView> target(view);
    auto *dialog = new ReceiveDialog(m_runner, view->folderContext()->context().root, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &ReceiveDialog::repositoryChanged, this, [target] {
        if (target) {
            target->folderContext()->refresh();
        }
    });
    connect(dialog, &ReceiveDialog::conflictsRequested, this, &MainWindow::openConflicts, Qt::QueuedConnection);
    const QString root = view->folderContext()->context().root;
    connect(dialog, &ReceiveDialog::connectRequested, this, [this, root] {
        openConnectWizard(root);
    }, Qt::QueuedConnection);
    connect(dialog, &ReceiveDialog::identitiesRequested, this, [this] {
        openIdentities();
    });
    dialog->resize(dialog->sizeHint().expandedTo(QSize(560, 240)));
    dialog->open();
    if (AdvancedMode::instance()->isOn()) {
        dialog->showStrategyChoice(); // merge or rebase (seção 7.4)
    } else {
        dialog->start();
    }
}

void MainWindow::openConnectWizard(const QString &repositoryRoot, bool changeAddress)
{
    if (repositoryRoot.isEmpty()) {
        return;
    }
    auto *wizard = new ConnectWizard(m_runner, repositoryRoot, changeAddress ? ConnectWizard::Mode::ChangeAddress : ConnectWizard::Mode::Connect, this);
    wizard->setAttribute(Qt::WA_DeleteOnClose);
    connect(wizard, &ConnectWizard::repositoryChanged, this, [this, repositoryRoot] {
        for (int i = 0; i < m_tabs->count(); ++i) {
            auto *view = qobject_cast<FolderView *>(m_tabs->widget(i));
            if (view && view->folderContext()->context().root == repositoryRoot) {
                view->folderContext()->refresh();
            }
        }
    });
    // Passo 7: the first send goes through "Enviar" (seção 7.3).
    connect(wizard, &ConnectWizard::sendRequested, this, [this, repositoryRoot] {
        FolderView *view = currentView();
        if (view && view->folderContext()->context().root == repositoryRoot) {
            requestSendDialog();
        }
    }, Qt::QueuedConnection);
    wizard->open();
}

void MainWindow::openIdentities(int tab)
{
    auto *dialog = new IdentitiesDialog(m_runner, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->showTab(static_cast<IdentitiesDialog::Tab>(tab));
    dialog->open();
}

void MainWindow::checkFirstUse()
{
    GitJob *job = m_runner->run(QString(), Identities::readGlobal());
    connect(job, &GitJob::finished, this, [this](GitJob *finished) {
        const GitResult result = finished->lastResult();
        if (!result.started || Identities::parseIdentity(result).isComplete()) {
            return; // no git (the window says so), or already known
        }
        auto *dialog = new FirstUseDialog(m_runner, this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        connect(dialog, &FirstUseDialog::identitiesRequested, this, [this] {
            openIdentities();
        }, Qt::QueuedConnection);
        dialog->open();
    });
}

void MainWindow::openConflicts()
{
    FolderView *view = currentView();
    if (!view || !view->folderContext()->context().isRepository()) {
        return;
    }
    QPointer<FolderView> target(view);
    auto *dialog = new ConflictsDialog(m_runner, view->folderContext()->context().root, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &ConflictsDialog::repositoryChanged, this, [target] {
        if (target) {
            target->folderContext()->refresh();
        }
    });
    dialog->resize(dialog->sizeHint().expandedTo(QSize(680, 440)));
    dialog->open();
}

void MainWindow::openHistory(const QString &repositoryRoot, const QString &relativePath, bool isFile)
{
    if (repositoryRoot.isEmpty()) {
        return;
    }
    QPointer<FolderView> target(currentView());
    auto *dialog = new HistoryDialog(m_runner, repositoryRoot, relativePath, isFile, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &HistoryDialog::repositoryChanged, this, [target] {
        if (target) {
            target->folderContext()->refresh();
        }
    });
    dialog->resize(dialog->sizeHint().expandedTo(QSize(820, 600)));
    dialog->show(); // not modal: the history can stay open beside the folder
}

void MainWindow::undoLastCommit()
{
    FolderView *view = currentView();
    if (!view || !view->folderContext()->context().isRepository()) {
        return;
    }
    QPointer<FolderView> target(view);
    UndoLastCommit::start(m_runner, view->folderContext()->context().root, this, [target](bool undone) {
        if (undone && target) {
            target->folderContext()->refresh();
        }
    });
}

void MainWindow::reload()
{
    if (FolderView *view = currentView()) {
        view->reload();
    }
}

void MainWindow::setupActions()
{
    KActionCollection *collection = actionCollection();

    QAction *newTab = collection->addAction(QStringLiteral("new_tab"));
    newTab->setText(i18nc("@action:inmenu File", "New &Tab"));
    newTab->setIcon(QIcon::fromTheme(QStringLiteral("tab-new")));
    KActionCollection::setDefaultShortcut(newTab, QKeySequence(Qt::CTRL | Qt::Key_T));
    connect(newTab, &QAction::triggered, this, [this] {
        openTab(currentUrl());
    });

    QAction *closeTabAction = collection->addAction(QStringLiteral("close_tab"));
    closeTabAction->setText(i18nc("@action:inmenu File", "&Close Tab"));
    closeTabAction->setIcon(QIcon::fromTheme(QStringLiteral("tab-close")));
    KActionCollection::setDefaultShortcut(closeTabAction, QKeySequence(Qt::CTRL | Qt::Key_W));
    connect(closeTabAction, &QAction::triggered, this, [this] {
        closeTab(m_tabs->currentIndex());
    });

    // Repository menu (specs.md, seção 7.3 e 7.7).
    m_sendAction = collection->addAction(QStringLiteral("send"));
    m_sendAction->setText(i18nc("@action push", "&Send…"));
    m_sendAction->setIconText(i18nc("@action:intoolbar push", "Send"));
    m_sendAction->setIcon(QIcon::fromTheme(QStringLiteral("cloud-upload"), QIcon::fromTheme(QStringLiteral("go-up"))));
    connect(m_sendAction, &QAction::triggered, this, &MainWindow::openSendDialog);

    m_receiveAction = collection->addAction(QStringLiteral("receive"));
    m_receiveAction->setText(i18nc("@action pull", "&Receive…"));
    m_receiveAction->setIconText(i18nc("@action:intoolbar pull", "Receive"));
    m_receiveAction->setIcon(QIcon::fromTheme(QStringLiteral("cloud-download"), QIcon::fromTheme(QStringLiteral("go-down"))));
    connect(m_receiveAction, &QAction::triggered, this, &MainWindow::openReceiveDialog);

    m_historyAction = collection->addAction(QStringLiteral("history"));
    m_historyAction->setText(i18nc("@action", "&History"));
    m_historyAction->setIcon(QIcon::fromTheme(QStringLiteral("view-history")));
    connect(m_historyAction, &QAction::triggered, this, [this] {
        if (FolderView *view = currentView()) {
            openHistory(view->folderContext()->context().root);
        }
    });

    m_conflictsAction = collection->addAction(QStringLiteral("conflicts"));
    m_conflictsAction->setText(i18nc("@action", "Resolve &Conflicts…"));
    m_conflictsAction->setIcon(QIcon::fromTheme(QStringLiteral("merge")));
    connect(m_conflictsAction, &QAction::triggered, this, &MainWindow::openConflicts);

    // Starting, cloning and connecting (seção 7.2).
    m_initializeAction = collection->addAction(QStringLiteral("initialize_here"));
    m_initializeAction->setText(i18nc("@action", "&Initialize Repository Here"));
    m_initializeAction->setIcon(QIcon::fromTheme(QStringLiteral("folder-new")));
    connect(m_initializeAction, &QAction::triggered, this, [this] {
        if (FolderView *view = currentView()) {
            view->initializeHere();
        }
    });

    m_cloneAction = collection->addAction(QStringLiteral("clone_here"));
    m_cloneAction->setText(i18nc("@action", "C&lone Here…"));
    m_cloneAction->setIcon(QIcon::fromTheme(QStringLiteral("folder-download")));
    connect(m_cloneAction, &QAction::triggered, this, [this] {
        if (FolderView *view = currentView()) {
            view->cloneHere();
        }
    });

    m_connectAction = collection->addAction(QStringLiteral("connect_server"));
    m_connectAction->setText(i18nc("@action", "Co&nnect to a Server…"));
    m_connectAction->setIcon(QIcon::fromTheme(QStringLiteral("network-connect")));
    connect(m_connectAction, &QAction::triggered, this, [this] {
        if (FolderView *view = currentView()) {
            openConnectWizard(view->folderContext()->context().root);
        }
    });

    m_changeServerAction = collection->addAction(QStringLiteral("change_server"));
    m_changeServerAction->setText(i18nc("@action", "Server &Address…"));
    m_changeServerAction->setIcon(QIcon::fromTheme(QStringLiteral("network-server")));
    connect(m_changeServerAction, &QAction::triggered, this, [this] {
        if (FolderView *view = currentView()) {
            openConnectWizard(view->folderContext()->context().root, true);
        }
    });

    m_trustFiltersAction = new KToggleAction(QIcon::fromTheme(QStringLiteral("security-medium")), i18nc("@action", "Trust This Repository's &Filters"), this);
    m_trustFiltersAction->setToolTip(i18nc("@info:tooltip", "Run the repository's own filters (git-crypt, Git LFS) also when reading the state of the files"));
    collection->addAction(QStringLiteral("trust_filters"), m_trustFiltersAction);
    connect(m_trustFiltersAction, &QAction::triggered, this, [this](bool checked) {
        FolderView *view = currentView();
        if (!view) {
            return;
        }
        if (checked) {
            m_trustFiltersAction->setChecked(view->trustFilters());
        } else {
            view->stopTrustingFilters();
        }
    });

    QAction *identities = collection->addAction(QStringLiteral("identities"));
    identities->setText(i18nc("@action:inmenu Settings", "&Identities and Connection…"));
    identities->setIcon(QIcon::fromTheme(QStringLiteral("preferences-desktop-user-password")));
    connect(identities, &QAction::triggered, this, [this] {
        openIdentities();
    });

    m_undoCommitAction = collection->addAction(QStringLiteral("undo_commit"));
    m_undoCommitAction->setText(i18nc("@action", "&Undo Last Commit"));
    m_undoCommitAction->setIcon(QIcon::fromTheme(QStringLiteral("edit-undo")));
    connect(m_undoCommitAction, &QAction::triggered, this, &MainWindow::undoLastCommit);

    // Transparency (P7 e seção 7.9).
    m_showCommandsAction = new KToggleAction(QIcon::fromTheme(QStringLiteral("code-context")), i18nc("@action", "Sho&w Commands"), this);
    m_showCommandsAction->setIconText(i18nc("@action:intoolbar", "Show Commands"));
    m_showCommandsAction->setToolTip(i18nc("@info:tooltip", "Before an action runs, show the Git commands it will run, ready to copy"));
    collection->addAction(QStringLiteral("show_commands"), m_showCommandsAction);
    connect(m_showCommandsAction, &QAction::toggled, this, [this](bool on) {
        CommandReview::setCurrent(on ? m_reviewGate.get() : nullptr);
    });

    m_commandLogAction = new KToggleAction(QIcon::fromTheme(QStringLiteral("view-list-text")), i18nc("@action", "Command &Log"), this);
    collection->addAction(QStringLiteral("command_log"), m_commandLogAction);
    KActionCollection::setDefaultShortcut(m_commandLogAction, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_L));
    connect(m_commandLogAction, &QAction::toggled, m_logPanel, &CommandLogPanel::setExpanded);
    connect(m_logPanel, &CommandLogPanel::expandedChanged, m_commandLogAction, &QAction::setChecked);

    // Modo avançado (seção 6.4), saved in the settings.
    m_advancedAction = new KToggleAction(QIcon::fromTheme(QStringLiteral("preferences-other")), i18nc("@action", "&Advanced Mode"), this);
    m_advancedAction->setIconText(i18nc("@action:intoolbar", "Advanced Mode"));
    m_advancedAction->setToolTip(i18nc("@info:tooltip", "Explicit staging area, Git's own terms and extra options such as rebase"));
    m_advancedAction->setChecked(AdvancedMode::instance()->isOn());
    collection->addAction(QStringLiteral("advanced_mode"), m_advancedAction);
    connect(m_advancedAction, &QAction::toggled, AdvancedMode::instance(), &AdvancedMode::setOn);
    connect(AdvancedMode::instance(), &AdvancedMode::changed, this, [this](bool on) {
        m_advancedAction->setChecked(on);
        applyGitTerms();
    });

    m_terminalAction = collection->addAction(QStringLiteral("open_terminal"));
    m_terminalAction->setText(i18nc("@action", "Open &Terminal Here"));
    m_terminalAction->setIconText(i18nc("@action:intoolbar", "Terminal"));
    m_terminalAction->setIcon(QIcon::fromTheme(QStringLiteral("utilities-terminal")));
    KActionCollection::setDefaultShortcut(m_terminalAction, QKeySequence(Qt::SHIFT | Qt::Key_F4));
    connect(m_terminalAction, &QAction::triggered, this, &MainWindow::openTerminalHere);

    KStandardAction::back(this, &MainWindow::goBack, collection);
    KStandardAction::forward(this, &MainWindow::goForward, collection);
    KStandardAction::up(this, &MainWindow::goUp, collection);
    KStandardAction::home(this, &MainWindow::goHome, collection);
    // F5: the folder and its Git state are read again ("quando o usuário pede").
    KStandardAction::redisplay(this, &MainWindow::reload, collection);
    KStandardAction::quit(qApp, &QApplication::closeAllWindows, collection);

    // Settings → Color Scheme: system default, Breeze, Breeze Dark and every
    // installed scheme; the choice is saved by the manager (specs.md, seção 6.5).
    collection->addAction(QStringLiteral("colorscheme_menu"), KColorSchemeMenu::createMenu(KColorSchemeManager::instance(), this));

    QAction *language = collection->addAction(QStringLiteral("app_language"));
    language->setText(i18nc("@action:inmenu Settings", "Application &Language…"));
    language->setIcon(QIcon::fromTheme(QStringLiteral("preferences-desktop-locale")));
    connect(language, &QAction::triggered, this, &MainWindow::showLanguageDialog);
}

int MainWindow::tabCount() const
{
    return m_tabs->count();
}

int MainWindow::currentTabIndex() const
{
    return m_tabs->currentIndex();
}

QUrl MainWindow::currentUrl() const
{
    const FolderView *view = currentView();
    return view ? view->url() : QUrl();
}

void MainWindow::openTab(const QUrl &url)
{
    auto *view = new FolderView(m_runner, m_placesModel, url, m_tabs);
    connect(view, &FolderView::urlChanged, this, [this, view] {
        viewUrlChanged(view);
    });
    connect(view, &FolderView::repositoryEntered, m_repositories, &RepositoryList::addRecent);
    connect(view, &FolderView::repositoryStateKnown, m_repositoryPanel, &RepositoryPanel::setRepositoryState);
    connect(view, &FolderView::historyRequested, this, &MainWindow::openHistory);
    connect(view, &FolderView::conflictsRequested, this, &MainWindow::openConflicts);
    connect(view, &FolderView::connectRequested, this, [this](const QString &root) {
        openConnectWizard(root);
    });
    connect(view, &FolderView::identitiesRequested, this, [this] {
        openIdentities();
    });
    connect(view, &FolderView::stateChanged, this, [this, view] {
        if (view == currentView()) {
            updateRepositoryActions();
        }
    });

    const int index = m_tabs->addTab(view, QIcon::fromTheme(QStringLiteral("folder")), escapeMnemonic(folderTitle(url)));
    m_tabs->setTabToolTip(index, url.toDisplayString(QUrl::PreferLocalFile));
    m_tabs->setCurrentIndex(index);
    m_tabs->setTabsClosable(m_tabs->count() > 1);
    view->setFocus();
}

void MainWindow::closeTab(int index)
{
    if (m_tabs->count() <= 1 || index < 0 || index >= m_tabs->count()) {
        return;
    }
    QWidget *view = m_tabs->widget(index);
    m_tabs->removeTab(index);
    view->deleteLater();
    m_tabs->setTabsClosable(m_tabs->count() > 1);
}

void MainWindow::showLanguageDialog()
{
    LanguageDialog dialog(m_translations, this);
    dialog.exec();
}

void MainWindow::currentTabChanged()
{
    if (FolderView *view = currentView()) {
        setCaption(folderTitle(view->url()));
        m_places->setUrl(view->url());
        view->refreshStatusIfStale();
    }
    updateRepositoryActions();
}

void MainWindow::viewUrlChanged(FolderView *view)
{
    const int index = m_tabs->indexOf(view);
    if (index < 0) {
        return;
    }
    const QUrl url = view->url();
    m_tabs->setTabText(index, escapeMnemonic(folderTitle(url)));
    m_tabs->setTabToolTip(index, url.toDisplayString(QUrl::PreferLocalFile));
    if (view == currentView()) {
        currentTabChanged();
    }
}

void MainWindow::goBack()
{
    if (FolderView *view = currentView()) {
        view->goBack();
    }
}

void MainWindow::goForward()
{
    if (FolderView *view = currentView()) {
        view->goForward();
    }
}

void MainWindow::goUp()
{
    if (FolderView *view = currentView()) {
        view->goUp();
    }
}

void MainWindow::goHome()
{
    if (FolderView *view = currentView()) {
        view->goHome();
    }
}

FolderView *MainWindow::currentView() const
{
    return qobject_cast<FolderView *>(m_tabs->currentWidget());
}

} // namespace Waypoint
