#include "contextbar.h"

#include <KLocalizedString>
#include <KMessageBox>
#include <KMessageWidget>

#include <QAction>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLocale>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

namespace Waypoint
{

namespace
{
QString folderName(const QString &path)
{
    const QString name = QFileInfo(path).fileName();
    return name.isEmpty() ? path : name;
}
} // namespace

ContextBar::ContextBar(QWidget *parent)
    : QWidget(parent)
    , m_icon(new QLabel(this))
    , m_title(new QLabel(this))
    , m_detail(new QLabel(this))
    , m_message(new KMessageWidget(this))
{
    // Plain text: folder and branch names may contain anything, "<" included.
    m_title->setTextFormat(Qt::PlainText);
    m_title->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QFont titleFont = m_title->font();
    titleFont.setBold(true);
    m_title->setFont(titleFont);
    m_title->setWordWrap(true);
    m_detail->setTextFormat(Qt::PlainText);
    m_detail->setWordWrap(true);

    m_message->setWordWrap(true);
    m_message->setCloseButtonVisible(false);
    m_message->hide();

    m_trust = new QAction(QIcon::fromTheme(QStringLiteral("security-medium")), i18nc("@action:button", "Trust This Repository…"), this);
    connect(m_trust, &QAction::triggered, this, [this] {
        Q_EMIT trustRequested(m_dubiousPath);
    });
    m_trustFilters = new QAction(QIcon::fromTheme(QStringLiteral("security-medium")), i18nc("@action:button", "Trust These Filters…"), this);
    connect(m_trustFilters, &QAction::triggered, this, &ContextBar::trustFiltersRequested);
    m_conflicts = new QAction(QIcon::fromTheme(QStringLiteral("merge")), i18nc("@action:button", "Resolve Conflicts…"), this);
    connect(m_conflicts, &QAction::triggered, this, &ContextBar::conflictsRequested);

    auto *texts = new QVBoxLayout;
    texts->setSpacing(0);
    texts->addWidget(m_title);
    texts->addWidget(m_detail);

    // The first steps with a folder (seção 7.2), beside its description.
    const auto makeButton = [this](const QString &icon, const QString &text, void (ContextBar::*signal)()) {
        auto *button = new QToolButton(this);
        button->setIcon(QIcon::fromTheme(icon));
        button->setText(text);
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        button->setAutoRaise(true);
        button->hide();
        connect(button, &QToolButton::clicked, this, signal);
        return button;
    };
    m_initializeButton = makeButton(QStringLiteral("folder-new"), i18nc("@action:button", "Initialize Repository Here"), &ContextBar::initializeRequested);
    m_cloneButton = makeButton(QStringLiteral("folder-download"), i18nc("@action:button", "Clone Here…"), &ContextBar::cloneRequested);
    m_connectButton = makeButton(QStringLiteral("network-connect"), i18nc("@action:button", "Connect to a Server…"), &ContextBar::connectRequested);

    auto *row = new QHBoxLayout;
    row->addWidget(m_icon, 0, Qt::AlignTop);
    row->addLayout(texts, 1);
    row->addWidget(m_initializeButton, 0, Qt::AlignTop);
    row->addWidget(m_cloneButton, 0, Qt::AlignTop);
    row->addWidget(m_connectButton, 0, Qt::AlignTop);

    auto *layout = new QVBoxLayout(this);
    const int margin = style()->pixelMetric(QStyle::PM_LayoutTopMargin) / 2;
    layout->setContentsMargins(margin, margin, margin, margin);
    layout->addLayout(row);
    layout->addWidget(m_message);
}

void ContextBar::showContext(const RepoContext &context,
                             const RepositoryStatus *status,
                             int pendingChanges,
                             bool statusFailed,
                             bool mergeInProgress,
                             const Offers &offers,
                             bool rebaseInProgress)
{
    hideMessage();
    const bool outside = context.kind == RepoContext::Kind::Outside;
    const bool workTree = context.kind == RepoContext::Kind::WorkTree;
    m_initializeButton->setVisible(outside && offers.initialize);
    m_cloneButton->setVisible(outside && offers.clone);
    m_connectButton->setVisible(workTree && offers.connect && !mergeInProgress);
    m_dubiousPath.clear();
    m_title->setToolTip(QString());
    m_detail->clear();

    QString icon = QStringLiteral("folder");
    switch (context.kind) {
    case RepoContext::Kind::Outside:
        m_title->setText(i18nc("@info", "This folder is not in a repository."));
        break;

    case RepoContext::Kind::WorkTree: {
        icon = QStringLiteral("folder-git");
        QString branch;
        if (!status) {
            branch = i18nc("@info branch name while it is being read", "…");
        } else if (status->branch.detached) {
            branch = i18nc("@info branch name when HEAD is detached", "none — showing a specific commit");
        } else if (status->branch.initial) {
            branch = i18nc("@info branch name, then a note", "%1 (no commits yet)", status->branch.head);
        } else {
            branch = status->branch.head;
        }
        if (status && status->branch.detached && rebaseInProgress) {
            branch = i18nc("@info branch name during a rebase", "reapplying your commits (rebase)");
        }
        m_title->setText(m_advanced ? i18nc("@info advanced mode: repository name, then branch name; translations may add Git's term, as in Branch (branch)",
                                            "Repository: %1 · Branch: %2",
                                            folderName(context.root),
                                            branch)
                                    : i18nc("@info repository name, then branch name", "Repository: %1 · Branch: %2", folderName(context.root), branch));
        m_title->setToolTip(context.root);

        QStringList details;
        // The innermost repository always wins; the bar says so (specs.md, seção 7.1).
        if (context.submodule) {
            details << i18nc("@info", "Submodule of %1", folderName(context.superproject));
        } else if (context.nested) {
            details << i18nc("@info", "Inside the repository %1", folderName(context.superproject));
        }
        if (context.linkedWorktree) {
            details << i18nc("@info", "Additional worktree");
        }
        if (statusFailed) {
            details << i18nc("@info", "Could not read the state of the files.");
        } else if (status) {
            details << (pendingChanges == 0 ? i18nc("@info", "No pending changes")
                                            : i18ncp("@info", "%1 pending change", "%1 pending changes", pendingChanges));
            if (status->branch.hasAheadBehind && status->branch.ahead > 0) {
                details << i18ncp("@info", "%1 commit not sent", "%1 commits not sent", status->branch.ahead);
            }
            if (offers.connect) {
                details << i18nc("@info", "Not connected to a server");
            }
            if (!m_filters.isEmpty() && m_filtersTrusted) {
                details << i18nc("@info", "Own filters trusted");
            }
            if (m_advanced && !status->branch.upstream.isEmpty()) {
                details << i18nc("@info advanced mode: the branch on the server, such as origin/main", "Upstream: %1", status->branch.upstream);
            }
        }
        m_detail->setText(details.join(QStringLiteral(" · ")));

        // Why "Enviar" is off, most important first (seção 9).
        if (mergeInProgress && rebaseInProgress) {
            showMessage(KMessageWidget::Warning,
                        i18nc("@info",
                              "A rebase is in progress in this repository: your commits are being reapplied on top of the server's. "
                              "Resolve the conflicts and continue, or cancel it."));
            m_message->addAction(m_conflicts);
        } else if (mergeInProgress) {
            showMessage(KMessageWidget::Warning,
                        i18nc("@info", "A merge is in progress in this repository. Finish or cancel it before recording changes."));
            m_message->addAction(m_conflicts);
        } else if (status && status->branch.detached) {
            showMessage(KMessageWidget::Warning,
                        i18nc("@info",
                              "You are viewing a specific commit, outside of any branch. "
                              "Sending stays off until you go back to a branch."));
        } else if (context.folderIgnored) {
            showMessage(KMessageWidget::Information, i18nc("@info", "This folder is ignored by the repository (.gitignore): its files are not sent."));
        } else if (!m_filters.isEmpty() && !m_filtersTrusted) {
            // P9: they are neutralized; a file that uses them may look changed (seção 16, item 14).
            showMessage(KMessageWidget::Information,
                        i18nc("@info filter names",
                              "This repository has filters of its own (%1), such as git-crypt or Git LFS. For safety, Br Waypoint does not run them "
                              "when it reads the state of the files by itself, so files that use them may show as changed when they are not.",
                              QLocale().createSeparatedList(m_filters)));
            m_message->addAction(m_trustFilters);
        }
        break;
    }

    case RepoContext::Kind::Bare:
        icon = QStringLiteral("folder-locked");
        m_title->setText(i18nc("@info", "Bare repository"));
        showMessage(KMessageWidget::Information,
                    i18nc("@info",
                          "This is a bare repository: it only keeps the history and has no working folder, so it cannot be browsed as one. "
                          "Clone it to work on its files."));
        break;

    case RepoContext::Kind::InsideGitDir:
        icon = QStringLiteral("folder-locked");
        m_title->setText(i18nc("@info", "Internal folder of Git"));
        showMessage(KMessageWidget::Warning,
                    i18nc("@info",
                          "This is the internal folder of a repository (.git), where Git keeps the history. "
                          "Changing files here can damage the repository."));
        break;

    case RepoContext::Kind::DubiousOwnership:
        icon = QStringLiteral("folder-locked");
        m_title->setText(i18nc("@info", "Repository of another user"));
        m_dubiousPath = context.dubiousPath;
        showMessage(KMessageWidget::Warning,
                    i18nc("@info",
                          "Git refuses to work with this repository because it belongs to another user. "
                          "This is common on USB drives formatted as NTFS or exFAT and in other users' folders."),
                    context.errorDetail);
        m_message->addAction(m_trust);
        break;

    case RepoContext::Kind::GitMissing:
        // The window explains how to install Git.
        m_title->setText(i18nc("@info", "Git functions are not available."));
        break;

    case RepoContext::Kind::Error:
        m_title->setText(i18nc("@info", "Could not read the repository of this folder."));
        showMessage(KMessageWidget::Error, i18nc("@info", "Git reported an error. The original message is in the details."), context.errorDetail);
        break;
    }

    m_icon->setPixmap(QIcon::fromTheme(icon, QIcon::fromTheme(QStringLiteral("folder"))).pixmap(style()->pixelMetric(QStyle::PM_SmallIconSize)));
    m_detail->setVisible(!m_detail->text().isEmpty());
}

void ContextBar::showMessage(int type, const QString &text, const QString &details)
{
    m_message->setMessageType(static_cast<KMessageWidget::MessageType>(type));
    m_message->setText(text);
    m_message->setToolTip(details);
    if (!details.isEmpty()) {
        auto *showDetails = new QAction(QIcon::fromTheme(QStringLiteral("documentinfo")), i18nc("@action:button", "Details"), m_message);
        connect(showDetails, &QAction::triggered, this, [this, text, details] {
            KMessageBox::detailedError(this, text, details);
        });
        m_message->addAction(showDetails);
    }
    m_message->setVisible(true);
}

void ContextBar::hideMessage()
{
    const QList<QAction *> actions = m_message->actions();
    for (QAction *action : actions) {
        m_message->removeAction(action);
        if (action != m_trust && action != m_conflicts && action != m_trustFilters) {
            action->deleteLater();
        }
    }
    m_message->setVisible(false);
}

QString ContextBar::titleText() const
{
    return m_title->text();
}

QString ContextBar::detailText() const
{
    return m_detail->text();
}

QString ContextBar::messageText() const
{
    return m_message->text();
}

bool ContextBar::isMessageVisible() const
{
    return !m_message->isHidden();
}

bool ContextBar::isTrustOffered() const
{
    return m_message->actions().contains(m_trust) && isMessageVisible();
}

void ContextBar::setAdvancedMode(bool advanced)
{
    m_advanced = advanced;
}

void ContextBar::setRepositoryFilters(const QStringList &filters, bool trusted)
{
    m_filters = filters;
    m_filtersTrusted = trusted;
}

bool ContextBar::isTrustFiltersOffered() const
{
    return m_message->actions().contains(m_trustFilters) && isMessageVisible();
}

bool ContextBar::isInitializeOffered() const
{
    return !m_initializeButton->isHidden();
}

bool ContextBar::isCloneOffered() const
{
    return !m_cloneButton->isHidden();
}

bool ContextBar::isConnectOffered() const
{
    return !m_connectButton->isHidden();
}

} // namespace Waypoint
