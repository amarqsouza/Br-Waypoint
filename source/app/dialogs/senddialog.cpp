#include "senddialog.h"

#include "dialogs/failuretexts.h"
#include "operations/staging.h"
#include "window/advancedmode.h"
#include "dialogs/undocommit.h"
#include "operations/commitoperation.h"
#include "operations/filechecks.h"
#include "operations/statusoperation.h"
#include "runner/gitrunner.h"
#include "theme/statecolors.h"
#include "views/foldercontext.h"

#include <KLocalizedString>
#include <KMessageWidget>

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QStackedWidget>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace Waypoint
{

namespace
{
constexpr int suggestedTitleLength = 72;

enum ItemRole {
    RawPathRole = Qt::UserRole,
    RawOriginalPathRole,
    SizeRole,
    SecretRole,
};

/// Git's progress phases (LC_ALL=C), in the user's language.
QString phaseText(const QString &phase)
{
    if (phase == QLatin1String("Enumerating objects") || phase == QLatin1String("Counting objects")) {
        return i18nc("@info:progress", "Counting what to send…");
    }
    if (phase == QLatin1String("Compressing objects")) {
        return i18nc("@info:progress", "Compressing…");
    }
    if (phase == QLatin1String("Writing objects")) {
        return i18nc("@info:progress", "Sending…");
    }
    if (phase == QLatin1String("Receiving objects") || phase == QLatin1String("Resolving deltas") || phase == QLatin1String("Unpacking objects")) {
        return i18nc("@info:progress", "Getting news from the server…");
    }
    return phase;
}

QString listOf(const QStringList &paths)
{
    return QLocale().createSeparatedList(paths);
}
} // namespace

SendDialog::SendDialog(GitRunner *runner, const QString &repositoryRoot, QWidget *parent)
    : QDialog(parent)
    , m_runner(runner)
    , m_root(repositoryRoot)
    , m_flow(new SendFlow(runner, repositoryRoot, this))
    , m_receiveFlow(new ReceiveFlow(runner, repositoryRoot, this))
    , m_advanced(AdvancedMode::instance()->isOn())
{
    setWindowTitle(i18nc("@title:window repository name", "Send — %1", QFileInfo(repositoryRoot).fileName()));

    m_steps = new QStackedWidget(this);
    m_steps->addWidget(buildDescribeStep());
    m_steps->addWidget(buildSendStep());

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_steps);

    connect(m_flow, &SendFlow::prepared, this, &SendDialog::sendPrepared);
    connect(m_flow, &SendFlow::finished, this, &SendDialog::sendFinished);
    connect(m_flow, &SendFlow::progress, this, &SendDialog::sendProgress);
    connect(m_receiveFlow, &ReceiveFlow::finished, this, &SendDialog::received);
    connect(m_receiveFlow, &ReceiveFlow::progress, this, &SendDialog::sendProgress);

    load();
}

SendDialog::~SendDialog() = default;

// ------------------------------------------------------------------ step 1

QWidget *SendDialog::buildDescribeStep()
{
    auto *page = new QWidget(this);

    m_describeMessage = new KMessageWidget(page);
    m_describeMessage->setWordWrap(true);
    m_describeMessage->setCloseButtonVisible(false);
    m_describeMessage->hide();

    auto *descriptionLabel = new QLabel(i18nc("@label:textbox", "Description:"), page);
    m_description = new QPlainTextEdit(page);
    m_description->setPlaceholderText(i18nc("@info:placeholder", "First line: what changed, in a few words.\nNext lines: optional details."));
    m_description->setTabChangesFocus(true);
    descriptionLabel->setBuddy(m_description);
    m_titleCounter = new QLabel(page);
    connect(m_description, &QPlainTextEdit::textChanged, this, &SendDialog::updateDescribeState);

    // The files, all checked, folded under "Detalhes" (seção 7.3).
    m_detailsToggle = new QToolButton(page);
    m_detailsToggle->setCheckable(true);
    m_detailsToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_detailsToggle->setArrowType(Qt::RightArrow);
    m_detailsToggle->setAutoRaise(true);

    m_filesBox = new QWidget(page);
    m_files = new QTreeWidget(m_filesBox);
    m_files->setColumnCount(2);
    m_files->setHeaderLabels({i18nc("@title:column", "File"), i18nc("@title:column", "State")});
    m_files->setRootIsDecorated(false);
    m_files->setUniformRowHeights(true);
    m_files->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_files->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_files->header()->setStretchLastSection(false);
    connect(m_files, &QTreeWidget::itemChanged, this, &SendDialog::fileToggled);

    // Advanced mode: the staging area, explicit (seção 6.4).
    m_stagingNote = new KMessageWidget(page);
    m_stagingNote->setMessageType(KMessageWidget::Information);
    m_stagingNote->setWordWrap(true);
    m_stagingNote->setCloseButtonVisible(false);
    m_stagingNote->setText(i18nc("@info",
                                 "Advanced mode: the checked files are in the staging area. Checking a file stages it (git add), unchecking unstages it "
                                 "(git reset); the commit takes the staging area as it is. A half-checked file also has changes that are not staged."));
    m_stagingNote->setVisible(m_advanced);

    auto *checkAll = new QPushButton(i18nc("@action:button", "Check All"), m_filesBox);
    auto *checkNone = new QPushButton(i18nc("@action:button", "Uncheck All"), m_filesBox);
    connect(checkAll, &QPushButton::clicked, this, [this] {
        setAllChecked(true);
    });
    connect(checkNone, &QPushButton::clicked, this, [this] {
        setAllChecked(false);
    });
    auto *filesButtons = new QHBoxLayout;
    filesButtons->addWidget(checkAll);
    filesButtons->addWidget(checkNone);
    filesButtons->addStretch();

    auto *filesLayout = new QVBoxLayout(m_filesBox);
    filesLayout->setContentsMargins(0, 0, 0, 0);
    filesLayout->addWidget(m_files);
    filesLayout->addLayout(filesButtons);
    m_filesBox->hide();
    connect(m_detailsToggle, &QToolButton::toggled, this, [this](bool open) {
        m_filesBox->setVisible(open);
        m_detailsToggle->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
    });

    m_checkedCount = new QLabel(page);

    // Warnings before advancing.
    m_sizeWarning = new KMessageWidget(page);
    m_sizeWarning->setWordWrap(true);
    m_sizeWarning->setCloseButtonVisible(false);
    m_sizeWarning->hide();
    auto *uncheckLarge = new QAction(QIcon::fromTheme(QStringLiteral("dialog-cancel")), i18nc("@action:button", "Uncheck These Files"), m_sizeWarning);
    connect(uncheckLarge, &QAction::triggered, this, [this] {
        uncheckWhere([](QTreeWidgetItem *item) {
            return item->data(0, SizeRole).toLongLong() >= FileChecks::largeFileBytes;
        });
    });
    m_sizeWarning->addAction(uncheckLarge);

    m_secretWarning = new KMessageWidget(page);
    m_secretWarning->setMessageType(KMessageWidget::Warning);
    m_secretWarning->setWordWrap(true);
    m_secretWarning->setCloseButtonVisible(false);
    m_secretWarning->hide();
    auto *uncheckSecrets = new QAction(QIcon::fromTheme(QStringLiteral("dialog-cancel")), i18nc("@action:button", "Uncheck These Files"), m_secretWarning);
    connect(uncheckSecrets, &QAction::triggered, this, [this] {
        uncheckWhere([](QTreeWidgetItem *item) {
            return item->data(0, SecretRole).toBool();
        });
    });
    m_secretWarning->addAction(uncheckSecrets);

    // Name and e-mail, only when missing (seção 8.1).
    m_identityBox = new QWidget(page);
    auto *identityNote = new KMessageWidget(m_identityBox);
    identityNote->setMessageType(KMessageWidget::Information);
    identityNote->setWordWrap(true);
    identityNote->setCloseButtonVisible(false);
    identityNote->setText(
        i18nc("@info", "Tell Git your name and e-mail. They go with every commit and are saved in the Git settings of this computer."));
    m_name = new QLineEdit(m_identityBox);
    m_email = new QLineEdit(m_identityBox);
    connect(m_name, &QLineEdit::textChanged, this, &SendDialog::updateDescribeState);
    connect(m_email, &QLineEdit::textChanged, this, &SendDialog::updateDescribeState);
    auto *identityForm = new QFormLayout;
    identityForm->addRow(i18nc("@label:textbox", "Name:"), m_name);
    identityForm->addRow(i18nc("@label:textbox", "E-mail:"), m_email);
    auto *identityLayout = new QVBoxLayout(m_identityBox);
    identityLayout->setContentsMargins(0, 0, 0, 0);
    identityLayout->addWidget(identityNote);
    identityLayout->addLayout(identityForm);
    m_identityBox->hide();

    m_sendRightAway = new QCheckBox(i18nc("@option:check", "Send right after recording"), page);

    auto *buttons = new QDialogButtonBox(page);
    m_advanceButton = buttons->addButton(i18nc("@action:button record the commit", "Next"), QDialogButtonBox::AcceptRole);
    m_advanceButton->setIcon(QIcon::fromTheme(QStringLiteral("go-next")));
    m_advanceButton->setDefault(true);
    m_cancelButton = buttons->addButton(QDialogButtonBox::Cancel);
    connect(m_advanceButton, &QPushButton::clicked, this, &SendDialog::advance);
    connect(m_cancelButton, &QPushButton::clicked, this, &SendDialog::reject);

    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_describeMessage);
    layout->addWidget(descriptionLabel);
    layout->addWidget(m_description, 2);
    layout->addWidget(m_titleCounter);
    layout->addWidget(m_stagingNote);
    layout->addWidget(m_detailsToggle, 0, Qt::AlignLeading);
    layout->addWidget(m_filesBox, 3);
    layout->addWidget(m_checkedCount);
    layout->addWidget(m_sizeWarning);
    layout->addWidget(m_secretWarning);
    layout->addWidget(m_identityBox);
    layout->addWidget(m_sendRightAway);
    layout->addWidget(buttons);
    return page;
}

void SendDialog::load(const QString &uncheck)
{
    m_loading = true;
    m_describeMessage->hide();
    FailureTexts::show(m_describeMessage, KMessageWidget::Information, i18nc("@info", "Reading the changes…"));
    updateDescribeState();

    // Clicked by the user: a full status, every untracked file listed.
    StatusOperation::Options options;
    options.origin = GitCommand::Origin::User;
    options.includeIgnored = false;
    options.untrackedAll = true;
    GitJob *job = m_runner->run(m_root, {IdentityOperation::readCommand(), StatusOperation::command(options)});
    connect(job, &GitJob::finished, this, [this, uncheck](GitJob *finished) {
        loaded(finished, uncheck);
    });
}

void SendDialog::loaded(GitJob *job, const QString &uncheck)
{
    m_loading = false;
    m_describeMessage->hide();
    const QList<GitResult> results = job->results();
    if (!job->succeeded() || results.size() != 2) {
        const GitResult failed = job->lastResult();
        FailureTexts::show(m_describeMessage, KMessageWidget::Error, FailureTexts::forFailure(classifyFailure(failed)), QString::fromUtf8(failed.standardError));
        updateDescribeState();
        return;
    }

    const Identity identity = IdentityOperation::parse(results.at(0));
    m_identityNeeded = !identity.isComplete();
    m_identityBox->setVisible(m_identityNeeded);
    if (m_identityNeeded) {
        m_name->setText(identity.name);
        m_email->setText(identity.email);
    }

    const RepositoryStatus status = StatusOperation::parse(results.at(1));
    populate(status, uncheck);
}

void SendDialog::populate(const RepositoryStatus &status, const QString &uncheck)
{
    m_initial = status.branch.initial;
    m_hasConflicts = false;

    const QSignalBlocker blocker(m_files);
    m_files->clear();
    for (const StatusEntry &entry : status.entries) {
        if (entry.isIgnored()) {
            continue;
        }
        if (entry.isConflicted()) {
            m_hasConflicts = true;
        }
        auto *item = new QTreeWidgetItem(m_files);
        QString text = entry.path;
        if (!entry.originalPath.isEmpty()) {
            text = i18nc("@item file name, then its old name", "%1 (renamed from %2)", entry.path, entry.originalPath);
        }
        const FileState state = FolderContext::stateFor(entry);
        item->setText(0, text);
        item->setToolTip(0, text);
        item->setText(1, QStringLiteral("%1  %2").arg(StateColors::letter(state), StateColors::description(state)));
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        if (m_advanced) {
            // The check is the staging area itself; half-checked: staged, with more changes not staged.
            item->setCheckState(0, !entry.isStaged() ? Qt::Unchecked : entry.hasWorkTreeChange() ? Qt::PartiallyChecked : Qt::Checked);
        } else {
            item->setCheckState(0, entry.path == uncheck ? Qt::Unchecked : Qt::Checked);
        }
        item->setData(0, RawPathRole, entry.rawPath);
        item->setData(0, RawOriginalPathRole, entry.rawOriginalPath);

        // The version that would be recorded is the one on disk.
        const QFileInfo file(m_root + QLatin1Char('/') + entry.path);
        const qint64 size = file.exists() && file.isFile() && !file.isSymLink() ? file.size() : 0;
        item->setData(0, SizeRole, size);
        item->setData(0, SecretRole, FileChecks::looksLikeSecret(entry.path));
    }
    m_files->sortItems(0, Qt::AscendingOrder);

    const int count = m_files->topLevelItemCount();
    m_detailsToggle->setText(i18ncp("@action:button", "Details (%1 file)", "Details (%1 files)", count));

    if (m_hasConflicts) {
        FailureTexts::show(m_describeMessage,
                           KMessageWidget::Warning,
                           i18nc("@info", "Some files are in conflict. Resolve the conflicts before recording the changes."));
    }

    if (count == 0) {
        // Nothing to record: maybe there are commits to send.
        showSendStep(false);
        return;
    }
    if (m_advanced) {
        m_detailsToggle->setChecked(true); // the staging area is the point of the advanced mode
        if (!uncheck.isEmpty()) {
            // After a refused large file: out of the staging area too.
            const QList<QTreeWidgetItem *> found = m_files->findItems(uncheck, Qt::MatchExactly);
            if (!found.isEmpty() && found.constFirst()->checkState(0) != Qt::Unchecked) {
                changeStaging(found, false);
                return;
            }
        }
    }
    updateDescribeState();
    m_description->setFocus();
}

QList<QTreeWidgetItem *> SendDialog::checkedItems() const
{
    QList<QTreeWidgetItem *> items;
    for (int i = 0; i < m_files->topLevelItemCount(); ++i) {
        QTreeWidgetItem *item = m_files->topLevelItem(i);
        if (item->checkState(0) == Qt::Checked || (m_advanced && item->checkState(0) == Qt::PartiallyChecked)) {
            items << item;
        }
    }
    return items;
}

void SendDialog::fileToggled(QTreeWidgetItem *item, int column)
{
    if (!m_advanced || column != 0) {
        updateDescribeState();
        return;
    }
    changeStaging({item}, item->checkState(0) != Qt::Unchecked);
}

void SendDialog::changeStaging(const QList<QTreeWidgetItem *> &items, bool stage)
{
    QList<QByteArray> paths;
    for (QTreeWidgetItem *item : items) {
        paths << item->data(0, RawPathRole).toByteArray();
        const QByteArray original = item->data(0, RawOriginalPathRole).toByteArray();
        if (!original.isEmpty()) {
            paths << original;
        }
    }
    if (paths.isEmpty()) {
        updateDescribeState();
        return;
    }
    m_busy = true;
    updateDescribeState();
    GitJob *job = m_runner->run(m_root, stage ? StagingOperation::stage(paths) : StagingOperation::unstage(paths));
    connect(job, &GitJob::finished, this, [this](GitJob *finished) {
        m_busy = false;
        if (!finished->succeeded() && !finished->wasDeclined()) {
            const GitResult failed = finished->lastResult();
            FailureTexts::show(m_describeMessage, KMessageWidget::Error, FailureTexts::forFailure(classifyFailure(failed)), QString::fromUtf8(failed.standardError));
        }
        Q_EMIT repositoryChanged();
        load(); // the list shows the staging area as it is now
    });
}

void SendDialog::setAdvancedMode(bool advanced)
{
    m_advanced = advanced;
    m_stagingNote->setVisible(advanced);
    load();
}

bool SendDialog::isAdvancedMode() const
{
    return m_advanced;
}

void SendDialog::setAllChecked(bool checked)
{
    if (m_advanced) {
        QList<QTreeWidgetItem *> items;
        for (int i = 0; i < m_files->topLevelItemCount(); ++i) {
            QTreeWidgetItem *item = m_files->topLevelItem(i);
            if ((item->checkState(0) == Qt::Checked) != checked) {
                items << item;
            }
        }
        changeStaging(items, checked);
        return;
    }
    {
        const QSignalBlocker blocker(m_files);
        for (int i = 0; i < m_files->topLevelItemCount(); ++i) {
            m_files->topLevelItem(i)->setCheckState(0, checked ? Qt::Checked : Qt::Unchecked);
        }
    }
    updateDescribeState();
}

void SendDialog::uncheckWhere(const std::function<bool(QTreeWidgetItem *)> &condition)
{
    if (m_advanced) {
        QList<QTreeWidgetItem *> items;
        for (int i = 0; i < m_files->topLevelItemCount(); ++i) {
            QTreeWidgetItem *item = m_files->topLevelItem(i);
            if (item->checkState(0) != Qt::Unchecked && condition(item)) {
                items << item;
            }
        }
        changeStaging(items, false);
        return;
    }
    {
        const QSignalBlocker blocker(m_files);
        for (int i = 0; i < m_files->topLevelItemCount(); ++i) {
            QTreeWidgetItem *item = m_files->topLevelItem(i);
            if (condition(item)) {
                item->setCheckState(0, Qt::Unchecked);
            }
        }
    }
    updateDescribeState();
}

void SendDialog::updateWarnings()
{
    QStringList refused;
    QStringList large;
    QStringList secrets;
    for (QTreeWidgetItem *item : checkedItems()) {
        const qint64 size = item->data(0, SizeRole).toLongLong();
        const QString path = item->text(0);
        if (size >= FileChecks::refusedFileBytes) {
            refused << path;
        } else if (size >= FileChecks::largeFileBytes) {
            large << path;
        }
        if (item->data(0, SecretRole).toBool()) {
            secrets << path;
        }
    }

    if (!refused.isEmpty()) {
        m_sizeWarning->setMessageType(KMessageWidget::Error);
        m_sizeWarning->setText(i18nc("@info list of files",
                                     "Files over 100 MB: GitHub refuses them, and the send would fail. Uncheck them: %1",
                                     listOf(refused + large)));
        m_sizeWarning->show();
    } else if (!large.isEmpty()) {
        m_sizeWarning->setMessageType(KMessageWidget::Warning);
        m_sizeWarning->setText(i18nc("@info list of files", "Files over 50 MB: GitHub warns about large files. Consider unchecking them: %1", listOf(large)));
        m_sizeWarning->show();
    } else {
        m_sizeWarning->hide();
    }

    if (!secrets.isEmpty()) {
        m_secretWarning->setText(i18nc("@info list of files",
                                       "These files look like passwords or keys: %1. Uncheck them so they are not sent; ignore them for good with .gitignore.",
                                       listOf(secrets)));
        m_secretWarning->show();
    } else {
        m_secretWarning->hide();
    }
}

void SendDialog::updateDescribeState()
{
    const QString title = CommitOperation::title(m_description->toPlainText());
    const int length = static_cast<int>(title.size());
    m_titleCounter->setText(length > suggestedTitleLength
                                ? i18nc("@info", "Title: %1 characters. A title of up to %2 is easier to read.", length, suggestedTitleLength)
                                : i18nc("@info", "Title: %1 of %2 suggested characters.", length, suggestedTitleLength));

    const int checked = static_cast<int>(checkedItems().size());
    m_checkedCount->setText(m_advanced ? i18ncp("@info advanced mode", "%1 file in the staging area of %2", "%1 files in the staging area of %2", checked, m_files->topLevelItemCount())
                                       : i18ncp("@info", "%1 file checked of %2", "%1 files checked of %2", checked, m_files->topLevelItemCount()));
    updateWarnings();

    const bool busy = m_busy || m_loading;
    m_description->setReadOnly(busy);
    m_files->setEnabled(!busy);
    m_name->setEnabled(!busy);
    m_email->setEnabled(!busy);
    m_advanceButton->setEnabled(canAdvance());
}

bool SendDialog::canAdvance() const
{
    if (m_busy || m_loading || m_hasConflicts) {
        return false;
    }
    if (CommitOperation::title(m_description->toPlainText()).isEmpty() || checkedItems().isEmpty()) {
        return false;
    }
    if (m_identityNeeded && (!IdentityOperation::isValidName(m_name->text()) || !IdentityOperation::isValidEmail(m_email->text()))) {
        return false;
    }
    return true;
}

void SendDialog::advance()
{
    if (!canAdvance()) {
        return;
    }
    m_busy = true;
    m_sendWhenRecorded = m_sendRightAway->isChecked();
    FailureTexts::show(m_describeMessage, KMessageWidget::Information, i18nc("@info", "Recording…"));
    updateDescribeState();

    if (!m_identityNeeded) {
        commit();
        return;
    }
    // Name and e-mail first, in the global settings (decided on 10/12/2026).
    const Identity identity{m_name->text().trimmed(), m_email->text().trimmed()};
    GitJob *job = m_runner->run(QString(), IdentityOperation::writeGlobalCommands(identity));
    connect(job, &GitJob::finished, this, [this](GitJob *finished) {
        if (finished->wasDeclined()) {
            m_busy = false;
            m_describeMessage->hide();
            updateDescribeState();
            return;
        }
        if (!finished->succeeded()) {
            m_busy = false;
            const GitResult failed = finished->lastResult();
            FailureTexts::show(m_describeMessage, KMessageWidget::Error, FailureTexts::forFailure(classifyFailure(failed)), QString::fromUtf8(failed.standardError));
            updateDescribeState();
            return;
        }
        m_identityNeeded = false;
        m_identityBox->hide();
        commit();
    });
}

void SendDialog::commit()
{
    CommitOperation::Input input;
    input.message = m_description->toPlainText();
    input.initial = m_initial;
    // Advanced mode: the staging area exactly as it is (seção 7.3).
    input.mode = m_advanced ? CommitOperation::Mode::Advanced : CommitOperation::Mode::Standard;
    for (QTreeWidgetItem *item : checkedItems()) {
        input.paths << item->data(0, RawPathRole).toByteArray();
        const QByteArray original = item->data(0, RawOriginalPathRole).toByteArray();
        if (!original.isEmpty()) {
            input.paths << original; // a rename is both paths
        }
    }
    GitJob *job = m_runner->run(m_root, CommitOperation::commands(input));
    connect(job, &GitJob::finished, this, &SendDialog::commitFinished);
}

void SendDialog::commitFinished(GitJob *job)
{
    m_busy = false;
    if (job->wasDeclined()) {
        m_describeMessage->hide();
        updateDescribeState();
        return;
    }
    if (!job->succeeded()) {
        const GitResult failed = job->lastResult();
        const GitFailure failure = classifyFailure(failed);
        FailureTexts::show(m_describeMessage,
                           KMessageWidget::Error,
                           FailureTexts::forFailure(failure),
                           QString::fromUtf8(failed.standardError + failed.standardOutput).trimmed());
        updateDescribeState();
        if (failure == GitFailure::NothingToCommit) {
            load();
        }
        return;
    }
    Q_EMIT repositoryChanged();
    showSendStep(true);
    if (m_sendWhenRecorded) {
        startSending();
    }
}

// ------------------------------------------------------------------ step 2

QWidget *SendDialog::buildSendStep()
{
    auto *page = new QWidget(this);

    m_sendTitle = new QLabel(page);
    QFont titleFont = m_sendTitle->font();
    titleFont.setBold(true);
    m_sendTitle->setFont(titleFont);
    m_sendTitle->setWordWrap(true);

    m_sendMessage = new KMessageWidget(page);
    m_sendMessage->setWordWrap(true);
    m_sendMessage->setCloseButtonVisible(false);
    m_sendMessage->hide();

    m_destination = new QLabel(page);
    m_destination->setTextFormat(Qt::PlainText);
    m_destination->setWordWrap(true);
    m_destination->hide();

    m_historyWarning = new KMessageWidget(page);
    m_historyWarning->setWordWrap(true);
    m_historyWarning->setCloseButtonVisible(false);
    m_historyWarning->hide();

    m_phase = new QLabel(page);
    m_phase->hide();
    m_progress = new QProgressBar(page);
    m_progress->hide();

    auto *buttons = new QDialogButtonBox(page);
    m_sendButton = buttons->addButton(i18nc("@action:button push", "Send"), QDialogButtonBox::AcceptRole);
    m_sendButton->setIcon(QIcon::fromTheme(QStringLiteral("cloud-upload"), QIcon::fromTheme(QStringLiteral("go-up"))));
    m_sendButton->setDefault(true);
    m_laterButton = buttons->addButton(i18nc("@action:button", "Send Later"), QDialogButtonBox::RejectRole);
    m_correctButton = buttons->addButton(i18nc("@action:button", "Correct Description…"), QDialogButtonBox::ActionRole);
    m_undoButton = buttons->addButton(i18nc("@action:button", "Undo Last Commit"), QDialogButtonBox::ActionRole);
    m_undoButton->setIcon(QIcon::fromTheme(QStringLiteral("edit-undo")));
    m_undoButton->hide();
    m_receiveButton = buttons->addButton(i18nc("@action:button", "Receive and Try Again"), QDialogButtonBox::ActionRole);
    m_receiveButton->setIcon(QIcon::fromTheme(QStringLiteral("cloud-download"), QIcon::fromTheme(QStringLiteral("go-down"))));
    m_receiveButton->hide();
    m_joinButton = buttons->addButton(i18nc("@action:button", "Join with the Server's Content"), QDialogButtonBox::ActionRole);
    m_joinButton->hide();
    m_connectButton = buttons->addButton(i18nc("@action:button", "Connect to a Server…"), QDialogButtonBox::ActionRole);
    m_connectButton->setIcon(QIcon::fromTheme(QStringLiteral("network-connect")));
    m_connectButton->hide();
    m_identitiesButton = buttons->addButton(i18nc("@action:button", "Open Identities and Connection"), QDialogButtonBox::ActionRole);
    m_identitiesButton->setIcon(QIcon::fromTheme(QStringLiteral("preferences-desktop-user-password")));
    m_identitiesButton->hide();
    m_stopButton = buttons->addButton(QDialogButtonBox::Cancel);
    m_stopButton->hide();
    m_closeButton = buttons->addButton(QDialogButtonBox::Close);
    m_closeButton->hide();
    connect(m_sendButton, &QPushButton::clicked, this, &SendDialog::startSending);
    connect(m_laterButton, &QPushButton::clicked, this, &SendDialog::reject);
    connect(m_correctButton, &QPushButton::clicked, this, &SendDialog::correctDescription);
    connect(m_undoButton, &QPushButton::clicked, this, &SendDialog::undoLastCommit);
    connect(m_receiveButton, &QPushButton::clicked, this, [this] {
        receiveAndRetry(false);
    });
    connect(m_joinButton, &QPushButton::clicked, this, [this] {
        receiveAndRetry(true);
    });
    connect(m_stopButton, &QPushButton::clicked, this, [this] {
        m_flow->cancel();
        m_receiveFlow->cancel();
    });
    connect(m_closeButton, &QPushButton::clicked, this, &SendDialog::accept);
    connect(m_connectButton, &QPushButton::clicked, this, [this] {
        // The commits stay recorded; the wizard takes over (seção 7.2.4).
        Q_EMIT connectRequested();
        accept();
    });
    connect(m_identitiesButton, &QPushButton::clicked, this, &SendDialog::identitiesRequested);

    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_sendTitle);
    layout->addWidget(m_sendMessage);
    layout->addWidget(m_destination);
    layout->addWidget(m_historyWarning);
    layout->addStretch();
    layout->addWidget(m_phase);
    layout->addWidget(m_progress);
    layout->addWidget(buttons);
    return page;
}

void SendDialog::showSendStep(bool justRecorded)
{
    m_steps->setCurrentIndex(1);
    m_sendTitle->setText(justRecorded ? i18nc("@info", "Changes recorded on your computer.") : i18nc("@info", "There are no pending changes to record."));
    m_sendMessage->hide();
    m_destination->hide();
    m_historyWarning->hide();
    m_undoButton->hide();
    m_confirmPending = false;
    m_sendButton->setText(i18nc("@action:button push", "Send"));
    m_correctButton->hide();
    checkCanCorrect();
    m_sendButton->setFocus();
}

void SendDialog::checkCanCorrect()
{
    // "Corrigir descrição" only while the commit is not on a server.
    GitJob *job = m_runner->run(m_root, {GitCommand::automatic({QStringLiteral("rev-parse"), QStringLiteral("--verify"), QStringLiteral("-q"), QStringLiteral("HEAD")}).accepting({0, 1}),
                                         SentCheck::command().accepting({0, 128})});
    connect(job, &GitJob::finished, this, [this](GitJob *finished) {
        const QList<GitResult> results = finished->results();
        const bool hasCommit = !results.isEmpty() && results.at(0).exitCode == 0;
        const bool sent = results.size() == 2 && SentCheck::isOnServer(results.at(1));
        m_correctButton->setVisible(hasCommit && !sent && !m_sent);
    });
}

void SendDialog::setSendBusy(bool busy, const QString &phase)
{
    m_busy = busy;
    m_phase->setVisible(busy);
    m_phase->setText(phase);
    m_progress->setVisible(busy);
    if (busy) {
        m_progress->setRange(0, 0);
    }
    m_sendButton->setEnabled(!busy);
    m_laterButton->setEnabled(!busy);
    m_correctButton->setEnabled(!busy);
    m_undoButton->setEnabled(!busy);
    m_receiveButton->setEnabled(!busy);
    m_joinButton->setEnabled(!busy);
    m_stopButton->setVisible(busy);
}

void SendDialog::startSending()
{
    if (m_busy || m_sent) {
        return;
    }
    m_sendMessage->hide();
    if (m_confirmPending) {
        // The destination or the warnings were shown: the user confirmed.
        m_confirmPending = false;
        setSendBusy(true, i18nc("@info:progress", "Sending…"));
        m_flow->send();
        return;
    }
    m_destination->hide();
    m_historyWarning->hide();
    setSendBusy(true, i18nc("@info:progress", "Getting news from the server…"));
    m_flow->prepare();
}

void SendDialog::sendPrepared(const SendTarget &target, const QList<SendWarning> &warnings)
{
    if (!target.setsUpstream && warnings.isEmpty()) {
        setSendBusy(true, i18nc("@info:progress", "Sending…"));
        m_flow->send();
        return;
    }

    // A new branch on the server or files that deserve a look: show first, send on a second click (seção 9).
    setSendBusy(false);
    QStringList lines;
    lines << i18nc("@info server name and address", "Destination: server %1 (%2), branch %3.", target.remote, target.remoteUrl, target.remoteRef.section(QLatin1Char('/'), 2));
    if (target.newBranchOnServer) {
        lines << i18nc("@info branch name", "The branch %1 does not exist on the server yet; it will be created.", target.branch);
    }
    lines << i18ncp("@info", "%1 commit will be sent.", "%1 commits will be sent.", target.commitsToSend);
    m_destination->setText(lines.join(QLatin1Char('\n')));
    m_destination->show();

    if (!warnings.isEmpty()) {
        QStringList refused;
        QStringList large;
        QStringList secrets;
        for (const SendWarning &warning : warnings) {
            if (warning.isRefused()) {
                refused << warning.path;
            } else if (warning.isLarge()) {
                large << warning.path;
            }
            if (warning.secretName) {
                secrets << warning.path;
            }
        }
        QStringList texts;
        if (!refused.isEmpty()) {
            texts << i18nc("@info list of files", "Over 100 MB, refused by GitHub: %1.", listOf(refused));
        }
        if (!large.isEmpty()) {
            texts << i18nc("@info list of files", "Over 50 MB: %1.", listOf(large));
        }
        if (!secrets.isEmpty()) {
            texts << i18nc("@info list of files", "Look like passwords or keys: %1.", listOf(secrets));
        }
        m_historyWarning->setMessageType(refused.isEmpty() ? KMessageWidget::Warning : KMessageWidget::Error);
        m_historyWarning->setText(i18nc("@info followed by lists of files",
                                        "The commits about to be sent include these files, even if they were removed later:\n%1",
                                        texts.join(QLatin1Char('\n'))));
        m_historyWarning->show();
    }

    m_confirmPending = true;
    m_sendButton->setText(i18nc("@action:button push to the named server", "Send to %1", target.remote));
    m_sendButton->setFocus();
}

void SendDialog::sendProgress(int percent, const QString &phase)
{
    m_progress->setRange(0, 100);
    m_progress->setValue(percent);
    m_phase->setText(phaseText(phase));
}

void SendDialog::sendFinished(const SendResult &result)
{
    setSendBusy(false);
    const FailureTexts::SendMessage message = FailureTexts::forSendResult(result);
    QString details;
    if (result.outcome == SendResult::Outcome::ServerRejected || result.outcome == SendResult::Outcome::LargeFileRefused) {
        // The server's message, untranslated (seção 9).
        details = result.serverMessage.isEmpty() ? result.details : result.serverMessage;
    } else if (result.outcome == SendResult::Outcome::Failed) {
        details = result.details;
    }
    FailureTexts::show(m_sendMessage, message.type, message.text, details);

    m_refusedFile = result.refusedFile;
    m_undoButton->setVisible(result.outcome == SendResult::Outcome::LargeFileRefused);
    // seção 9: the server is ahead → receive and try again; unrelated → join.
    m_receiveButton->setVisible(result.outcome == SendResult::Outcome::BehindServer);
    m_joinButton->setVisible(result.outcome == SendResult::Outcome::UnrelatedHistories);
    m_connectButton->setVisible(result.outcome == SendResult::Outcome::NoServer);
    m_identitiesButton->setVisible(result.outcome == SendResult::Outcome::Failed
                                   && (result.failure == GitFailure::AuthenticationFailed || result.failure == GitFailure::RepositoryNotFound));

    if (result.outcome == SendResult::Outcome::Sent) {
        m_sent = true;
        m_destination->hide();
        m_historyWarning->hide();
        m_sendButton->hide();
        m_laterButton->hide();
        m_correctButton->hide();
        m_closeButton->show();
        m_closeButton->setDefault(true);
        m_closeButton->setFocus();
        Q_EMIT repositoryChanged();
        return;
    }

    const bool canRetry = result.outcome == SendResult::Outcome::Failed || result.outcome == SendResult::Outcome::Canceled;
    m_sendButton->setText(canRetry ? i18nc("@action:button", "Try Again") : i18nc("@action:button push", "Send"));
    const bool pointless = result.outcome == SendResult::Outcome::NothingToSend || result.outcome == SendResult::Outcome::NoServer
        || result.outcome == SendResult::Outcome::NoBranch || result.outcome == SendResult::Outcome::NoCommits;
    m_sendButton->setEnabled(!pointless);
    if (pointless) {
        m_laterButton->setText(i18nc("@action:button", "Close"));
    }
}

void SendDialog::correctDescription()
{
    // The current description, to start from.
    GitJob *job = m_runner->run(m_root, GitCommand::automatic({QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--no-show-signature"), QStringLiteral("--format=%B")}));
    connect(job, &GitJob::finished, this, [this](GitJob *finished) {
        QDialog editor(this);
        editor.setWindowTitle(i18nc("@title:window", "Correct Description"));
        auto *text = new QPlainTextEdit(&editor);
        text->setPlainText(QString::fromUtf8(finished->lastResult().standardOutput).trimmed());
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &editor);
        buttons->button(QDialogButtonBox::Ok)->setText(i18nc("@action:button", "Correct"));
        connect(buttons, &QDialogButtonBox::accepted, &editor, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &editor, &QDialog::reject);
        connect(text, &QPlainTextEdit::textChanged, &editor, [text, buttons] {
            buttons->button(QDialogButtonBox::Ok)->setEnabled(!CommitOperation::title(text->toPlainText()).isEmpty());
        });
        auto *layout = new QVBoxLayout(&editor);
        layout->addWidget(text);
        layout->addWidget(buttons);
        if (editor.exec() != QDialog::Accepted) {
            return;
        }
        GitJob *amend = m_runner->run(m_root, AmendMessageOperation::command(text->toPlainText()));
        connect(amend, &GitJob::finished, this, [this](GitJob *done) {
            if (done->wasDeclined()) {
                return;
            }
            if (done->succeeded()) {
                FailureTexts::show(m_sendMessage, KMessageWidget::Positive, i18nc("@info", "Description corrected."));
                Q_EMIT repositoryChanged();
            } else {
                const GitResult failed = done->lastResult();
                FailureTexts::show(m_sendMessage, KMessageWidget::Error, FailureTexts::forFailure(classifyFailure(failed)), QString::fromUtf8(failed.standardError));
            }
        });
    });
}

void SendDialog::undoLastCommit()
{
    // After a refused large file (seção 9): the commit is undone and the
    // list comes back, with that file unchecked.
    const QString refused = m_refusedFile;
    UndoLastCommit::start(m_runner, m_root, this, [this, refused](bool undone) {
        if (!undone) {
            return;
        }
        Q_EMIT repositoryChanged();
        m_steps->setCurrentIndex(0);
        load(refused);
        FailureTexts::show(m_describeMessage,
                           KMessageWidget::Information,
                           i18nc("@info", "The last commit was undone and its changes are pending again. Uncheck the large file and record again."));
    });
}

void SendDialog::receiveAndRetry(bool joinUnrelated)
{
    if (m_busy) {
        return;
    }
    m_sendMessage->hide();
    m_receiveButton->hide();
    m_joinButton->hide();
    m_confirmPending = false;
    setSendBusy(true, i18nc("@info:progress", "Receiving from the server…"));
    m_receiveFlow->start(joinUnrelated);
}

void SendDialog::received(const ReceiveResult &result)
{
    setSendBusy(false);
    switch (result.outcome) {
    case ReceiveResult::Outcome::Received:
    case ReceiveResult::Outcome::AlreadyUpToDate:
        Q_EMIT repositoryChanged();
        startSending(); // and try again
        return;
    case ReceiveResult::Outcome::Conflicts:
        Q_EMIT repositoryChanged();
        Q_EMIT conflictsRequested();
        accept();
        return;
    default:
        break;
    }
    const FailureTexts::SendMessage message = FailureTexts::forReceiveResult(result);
    FailureTexts::show(m_sendMessage, message.type, message.text, result.outcome == ReceiveResult::Outcome::Failed ? result.details : QString());
    m_joinButton->setVisible(result.outcome == ReceiveResult::Outcome::UnrelatedHistories);
}

void SendDialog::reject()
{
    // Closing while sending or receiving: stop first. The server never applies half a send.
    if (m_flow->isBusy()) {
        m_flow->cancel();
    }
    if (m_receiveFlow->isBusy()) {
        m_receiveFlow->cancel();
    }
    QDialog::reject();
}

// ------------------------------------------------------------------ tests

void SendDialog::setSendRightAway(bool sendRightAway)
{
    m_sendRightAway->setChecked(sendRightAway);
}

bool SendDialog::isLoading() const
{
    return m_loading;
}

bool SendDialog::isConnectOffered() const
{
    return !m_connectButton->isHidden();
}

bool SendDialog::isIdentitiesOffered() const
{
    return !m_identitiesButton->isHidden();
}

bool SendDialog::isBusy() const
{
    return m_busy;
}

bool SendDialog::isOnSendStep() const
{
    return m_steps->currentIndex() == 1;
}

bool SendDialog::isIdentityAsked() const
{
    return !m_identityBox->isHidden();
}

QPlainTextEdit *SendDialog::descriptionEdit() const
{
    return m_description;
}

QTreeWidget *SendDialog::fileList() const
{
    return m_files;
}

QLineEdit *SendDialog::nameEdit() const
{
    return m_name;
}

QLineEdit *SendDialog::emailEdit() const
{
    return m_email;
}

QString SendDialog::titleCounterText() const
{
    return m_titleCounter->text();
}

QString SendDialog::sizeWarningText() const
{
    return m_sizeWarning->text();
}

bool SendDialog::isSizeWarningVisible() const
{
    return !m_sizeWarning->isHidden();
}

QString SendDialog::secretWarningText() const
{
    return m_secretWarning->text();
}

bool SendDialog::isSecretWarningVisible() const
{
    return !m_secretWarning->isHidden();
}

QString SendDialog::describeMessageText() const
{
    return m_describeMessage->isHidden() ? QString() : m_describeMessage->text();
}

QString SendDialog::sendMessageText() const
{
    return m_sendMessage->isHidden() ? QString() : m_sendMessage->text();
}

bool SendDialog::isSent() const
{
    return m_sent;
}

} // namespace Waypoint
