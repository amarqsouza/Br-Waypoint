#include "folderview.h"

#include "dialogs/clonedialog.h"
#include "dialogs/failuretexts.h"
#include "operations/gitfailure.h"
#include "operations/repositorysetup.h"
#include "runner/gitrunner.h"
#include "sidebar/repositorypanel.h"
#include "views/fileactions.h"
#include "views/filestatedelegate.h"
#include "views/foldercontext.h"
#include "window/advancedmode.h"
#include "window/filtertrust.h"
#include "window/contextbar.h"

#include <KConfigGroup>
#include <KDirLister>
#include <KDirOperator>
#include <KFileItem>
#include <KFilePlacesModel>
#include <KGuiItem>
#include <KIO/JobUiDelegateFactory>
#include <KIO/OpenUrlJob>
#include <KLocalizedString>
#include <KMessageBox>
#include <KSharedConfig>
#include <KStandardGuiItem>
#include <KUrlNavigator>

#include <QAbstractItemView>
#include <QDir>
#include <QLocale>
#include <QPointer>
#include <QVBoxLayout>

namespace Waypoint
{

namespace
{
KConfigGroup viewConfig()
{
    return KSharedConfig::openConfig()->group(QStringLiteral("FolderView"));
}
} // namespace

FolderView::FolderView(GitRunner *runner, KFilePlacesModel *places, const QUrl &url, QWidget *parent)
    : QWidget(parent)
    , m_runner(runner)
    , m_context(new FolderContext(runner, this))
    , m_contextBar(new ContextBar(this))
    , m_navigator(new KUrlNavigator(places, url, this))
    , m_operator(new KDirOperator(url, this))
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_contextBar);
    layout->addWidget(m_navigator);
    layout->addWidget(m_operator, 1);

    // View mode, sorting and hidden files are shared by all tabs and kept between sessions.
    KConfigGroup group = viewConfig();
    m_operator->readConfig(group);
    m_operator->setViewConfig(group);

    // The state of each file, only in this app's views (specs.md, seção 6.1).
    QPointer<FolderContext> context(m_context);
    FileStateDelegate::install(m_operator, [context](const KFileItem &item) -> std::optional<FileMark> {
        if (!context || !item.isLocalFile()) {
            return std::nullopt;
        }
        return context->markFor(item.localPath(), item.isDir());
    });
    // KDirOperator creates no view by itself: "Default" builds the one chosen
    // in the settings read above (as KDE's file dialog does). Done after
    // install(), so the new view gets the state delegate.
    m_operator->setViewMode(KFile::Default);

    connect(m_navigator, &KUrlNavigator::urlChanged, this, &FolderView::navigatorUrlChanged);
    connect(m_operator, &KDirOperator::urlEntered, this, &FolderView::operatorUrlEntered);
    connect(m_operator, &KDirOperator::fileSelected, this, &FolderView::openFile);

    // Files appearing, changing or going away in the folder: read the state again.
    if (KDirLister *lister = m_operator->dirLister()) {
        connect(lister, &KCoreDirLister::itemsAdded, m_context, &FolderContext::scheduleStatus);
        connect(lister, &KCoreDirLister::itemsDeleted, m_context, &FolderContext::scheduleStatus);
        connect(lister, &KCoreDirLister::refreshItems, m_context, &FolderContext::scheduleStatus);
    }

    connect(m_context, &FolderContext::contextChanged, this, &FolderView::contextChanged);
    connect(m_context, &FolderContext::statusChanged, this, &FolderView::statusChanged);
    connect(m_contextBar, &ContextBar::trustRequested, this, &FolderView::trustRepository);
    connect(m_contextBar, &ContextBar::conflictsRequested, this, &FolderView::conflictsRequested);
    connect(m_contextBar, &ContextBar::initializeRequested, this, &FolderView::initializeHere);
    connect(m_contextBar, &ContextBar::cloneRequested, this, &FolderView::cloneHere);
    connect(m_contextBar, &ContextBar::trustFiltersRequested, this, [this] {
        trustFilters();
    });
    connect(m_contextBar, &ContextBar::connectRequested, this, [this] {
        Q_EMIT connectRequested(m_context->context().root);
    });

    // Right-click on a file or folder (seção 6.2).
    m_fileActions = new FileActions(runner, m_context, m_operator, this);
    connect(m_fileActions, &FileActions::repositoryChanged, m_context, &FolderContext::refresh);
    connect(m_fileActions, &FileActions::historyRequested, this, [this](const QString &relativePath, bool isFile) {
        Q_EMIT historyRequested(m_context->context().root, relativePath, isFile);
    });

    connect(AdvancedMode::instance(), &AdvancedMode::changed, this, &FolderView::updateContextBar);

    updateContextBar();
    m_context->setFolder(url);
    setFocusProxy(m_operator);
}

FolderView::~FolderView()
{
    KConfigGroup group = viewConfig();
    m_operator->writeConfig(group);
}

QUrl FolderView::url() const
{
    return m_operator->url();
}

void FolderView::setUrl(const QUrl &url)
{
    m_navigator->setLocationUrl(url);
}

void FolderView::goBack()
{
    m_navigator->goBack();
}

void FolderView::goForward()
{
    m_navigator->goForward();
}

void FolderView::goUp()
{
    m_navigator->goUp();
}

void FolderView::goHome()
{
    m_navigator->setLocationUrl(QUrl::fromLocalFile(QDir::homePath()));
}

void FolderView::reload()
{
    m_operator->rereadDir();
    m_context->refresh();
}

void FolderView::refreshStatusIfStale()
{
    m_context->refreshStatusIfStale();
}

KDirOperator *FolderView::dirOperator() const
{
    return m_operator;
}

FolderContext *FolderView::folderContext() const
{
    return m_context;
}

ContextBar *FolderView::contextBar() const
{
    return m_contextBar;
}

FileActions *FolderView::fileActions() const
{
    return m_fileActions;
}

void FolderView::navigatorUrlChanged(const QUrl &url)
{
    if (!url.matches(m_operator->url(), QUrl::StripTrailingSlash)) {
        m_operator->setUrl(url, true);
    }
    m_context->setFolder(url);
    Q_EMIT urlChanged(url);
}

void FolderView::operatorUrlEntered(const QUrl &url)
{
    // The navigator keeps the back/forward history; it calls navigatorUrlChanged().
    m_navigator->setLocationUrl(url);
}

void FolderView::contextChanged()
{
    const RepoContext context = m_context->context();
    if (context.isRepository() && context.root != m_lastRoot) {
        Q_EMIT repositoryEntered(context.root);
    }
    m_lastRoot = context.isRepository() ? context.root : QString();
    updateContextBar();
    Q_EMIT stateChanged();
}

void FolderView::statusChanged()
{
    updateContextBar();
    if (QAbstractItemView *view = m_operator->view()) {
        view->viewport()->update();
    }
    if (m_context->hasStatus() && m_context->context().isRepository()) {
        Q_EMIT repositoryStateKnown(m_context->context().root, RepositoryPanel::hasChanges(m_context->status()));
    }
    Q_EMIT stateChanged();
}

void FolderView::updateContextBar()
{
    if (!m_context->hasContext()) {
        m_contextBar->hide();
        return;
    }
    const RepositoryStatus status = m_context->status();
    const QString folder = localFolder();
    ContextBar::Offers offers;
    offers.clone = !folder.isEmpty();
    offers.initialize = !folder.isEmpty() && !InitOperation::isProtectedFolder(folder, QDir::homePath());
    offers.connect = m_context->serversKnown() && m_context->servers().isEmpty();
    m_contextBar->setAdvancedMode(AdvancedMode::instance()->isOn());
    m_contextBar->setRepositoryFilters(m_context->repositoryFilters(), m_context->filtersTrusted());
    m_contextBar->showContext(m_context->context(),
                              m_context->hasStatus() ? &status : nullptr,
                              m_context->pendingChangeCount(),
                              m_context->statusFailed(),
                              m_context->mergeInProgress(),
                              offers,
                              m_context->pendingOperation() == PendingOperation::Rebase);
    m_contextBar->show();
}

QString FolderView::localFolder() const
{
    const QUrl url = m_context->folder();
    return url.isLocalFile() ? QDir::cleanPath(url.toLocalFile()) : QString();
}

void FolderView::initializeHere()
{
    const QString folder = localFolder();
    if (folder.isEmpty() || !m_runner || !m_context->hasContext()) {
        return;
    }
    const RepoContext context = m_context->context();
    if (InitOperation::isProtectedFolder(folder, QDir::homePath()) && AdvancedMode::instance()->isOn()) {
        // seção 7.2.1: allowed in the advanced mode, with a confirmation.
        const auto answer = KMessageBox::warningContinueCancel(this,
                                                               i18nc("@info folder path",
                                                                     "%1 is the home folder, the root or a system folder. A repository here shows, and offers to send, "
                                                                     "every file under it. Initialize it anyway?",
                                                                     folder),
                                                               i18nc("@title:window", "Initialize Repository Here"),
                                                               KGuiItem(i18nc("@action:button", "Initialize Anyway"), QStringLiteral("folder-new")),
                                                               KStandardGuiItem::cancel(),
                                                               QString(),
                                                               KMessageBox::Dangerous);
        if (answer != KMessageBox::Continue) {
            return;
        }
    } else if (InitOperation::isProtectedFolder(folder, QDir::homePath())) {
        // seção 7.2.1: a repository here would show and offer to send everything under it.
        KMessageBox::information(this,
                                 i18nc("@info",
                                       "A repository cannot be started in the home folder, in the root of the system or in a system folder: "
                                       "it would show, and offer to send, every file under it. "
                                       "Create a folder for the project and start the repository there."),
                                 i18nc("@title:window", "Initialize Repository Here"));
        return;
    }
    if (context.kind == RepoContext::Kind::WorkTree) {
        if (QDir::cleanPath(context.root) == folder) {
            KMessageBox::information(this, i18nc("@info", "This folder is already a repository."), i18nc("@title:window", "Initialize Repository Here"));
            return;
        }
        const auto answer = KMessageBox::warningContinueCancel(
            this,
            i18nc("@info",
                  "This folder is inside the repository %1. A new repository here is nested in it: "
                  "its files are no longer seen by the outer repository.",
                  context.root),
            i18nc("@title:window", "Initialize Repository Here"),
            KGuiItem(i18nc("@action:button", "Initialize Anyway"), QStringLiteral("folder-new")));
        if (answer != KMessageBox::Continue) {
            return;
        }
    } else if (context.kind != RepoContext::Kind::Outside) {
        return;
    }

    GitJob *job = m_runner->run(folder, InitOperation::command());
    connect(job, &GitJob::finished, this, [this](GitJob *finished) {
        if (!finished->succeeded() && !finished->wasDeclined()) {
            GitResult result = finished->lastResult();
            result.ok = false;
            KMessageBox::detailedError(this, FailureTexts::forFailure(classifyFailure(result)), QString::fromUtf8(result.standardError));
        }
        m_context->refresh();
        m_operator->rereadDir();
    });
}

bool FolderView::trustFilters(bool confirmed)
{
    const RepoContext context = m_context->context();
    if (!context.isRepository()) {
        return false;
    }
    if (!confirmed) {
        // P9 stops here only with the user's yes, for this repository alone.
        const QString filters = QLocale().createSeparatedList(m_context->repositoryFilters());
        const auto answer = KMessageBox::warningContinueCancel(
            this,
            i18nc("@info repository path, filter names",
                  "Trusting the filters of %1 lets programs configured by the repository (%2) run every time Br Waypoint reads the state of "
                  "its files, even without a click. Only trust filters you set up yourself, such as git-crypt or Git LFS, in repositories from a "
                  "source you know.",
                  context.root,
                  filters.isEmpty() ? QStringLiteral("—") : filters),
            i18nc("@title:window", "Trust the Filters of This Repository?"),
            KGuiItem(i18nc("@action:button", "Trust the Filters"), QStringLiteral("security-medium")),
            KStandardGuiItem::cancel(),
            QString(),
            KMessageBox::Dangerous);
        if (answer != KMessageBox::Continue) {
            return false;
        }
    }
    FilterTrust::instance()->setTrusted(context.root, true);
    m_context->refresh();
    return true;
}

void FolderView::stopTrustingFilters()
{
    const RepoContext context = m_context->context();
    if (context.isRepository()) {
        FilterTrust::instance()->setTrusted(context.root, false);
        m_context->refresh();
    }
}

void FolderView::cloneHere()
{
    const QString folder = localFolder();
    if (folder.isEmpty() || !m_runner) {
        return;
    }
    auto *dialog = new CloneDialog(m_runner, folder, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &CloneDialog::cloned, this, [this](const QString &path) {
        setUrl(QUrl::fromLocalFile(path));
    });
    connect(dialog, &CloneDialog::identitiesRequested, this, &FolderView::identitiesRequested);
    dialog->open();
}

void FolderView::trustRepository(const QString &path)
{
    // specs.md, seção 7.1: the confirmation warns what trusting means.
    const QString text = i18nc("@info",
                               "Trusting a repository allows its configuration to run programs on this computer. "
                               "Only trust repositories from a source you know.\n\nTrust %1?",
                               path);
    const auto answer = KMessageBox::warningContinueCancel(this,
                                                           text,
                                                           i18nc("@title:window", "Trust This Repository?"),
                                                           KGuiItem(i18nc("@action:button", "Trust"), QStringLiteral("security-medium")),
                                                           KStandardGuiItem::cancel(),
                                                           QString(),
                                                           KMessageBox::Dangerous);
    if (answer != KMessageBox::Continue || !m_runner) {
        return;
    }
    const GitCommand trust =
        GitCommand::user({QStringLiteral("config"), QStringLiteral("--global"), QStringLiteral("--add"), QStringLiteral("safe.directory"), path}).writing();
    GitJob *job = m_runner->run(QString(), trust);
    connect(job, &GitJob::finished, this, [this](GitJob *finished) {
        if (!finished->succeeded() && !finished->wasDeclined()) {
            KMessageBox::detailedError(this,
                                       i18nc("@info", "The repository could not be trusted."),
                                       QString::fromUtf8(finished->lastResult().standardError));
        }
        m_context->refresh();
    });
}

void FolderView::openFile(const KFileItem &item)
{
    // Opens with the user's default application. Executables are never run:
    // a file from a repository must not execute anything by a double click.
    auto *job = new KIO::OpenUrlJob(item.targetUrl(), item.mimetype());
    job->setRunExecutables(false);
    job->setUiDelegate(KIO::createDefaultJobUiDelegate(KJobUiDelegate::AutoHandlingEnabled, window()));
    job->start();
}

} // namespace Waypoint
