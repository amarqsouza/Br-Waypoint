#include "historydialog.h"

#include "runner/commandreview.h"

#include "dialogs/failuretexts.h"
#include "dialogs/trash.h"
#include "runner/gitrunner.h"
#include "theme/statecolors.h"

#include <KGuiItem>
#include <KLocalizedString>
#include <KMessageBox>
#include <KMessageWidget>
#include <KStandardGuiItem>

#include <QDialogButtonBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QSaveFile>
#include <QSplitter>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace Waypoint
{

namespace
{
QString statusText(char status)
{
    switch (status) {
    case 'A':
        return StateColors::description(FileState::New);
    case 'D':
        return StateColors::description(FileState::Removed);
    case 'R':
        return i18nc("@item file state in a commit", "Renamed");
    case 'C':
        return i18nc("@item file state in a commit", "Copied");
    default:
        return StateColors::description(FileState::Modified);
    }
}
} // namespace

HistoryDialog::HistoryDialog(GitRunner *runner, const QString &repositoryRoot, const QString &relativePath, bool isFile, QWidget *parent)
    : QDialog(parent)
    , m_runner(runner)
    , m_root(repositoryRoot)
    , m_path(relativePath)
    , m_isFile(isFile)
{
    setWindowTitle(relativePath.isEmpty() ? i18nc("@title:window repository name", "History — %1", QFileInfo(repositoryRoot).fileName())
                                          : i18nc("@title:window file or folder name", "History of %1", relativePath));

    m_message = new KMessageWidget(this);
    m_message->setWordWrap(true);
    m_message->setCloseButtonVisible(false);
    m_message->hide();

    m_commits = new QTreeWidget(this);
    m_commits->setColumnCount(4);
    m_commits->setHeaderLabels({i18nc("@title:column", "Description"), i18nc("@title:column", "Author"), i18nc("@title:column", "Date"), i18nc("@title:column number of files", "Files")});
    m_commits->setRootIsDecorated(false);
    m_commits->setUniformRowHeights(true);
    m_commits->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int column = 1; column < 4; ++column) {
        m_commits->header()->setSectionResizeMode(column, QHeaderView::ResizeToContents);
    }
    m_commits->header()->setStretchLastSection(false);
    connect(m_commits, &QTreeWidget::itemSelectionChanged, this, &HistoryDialog::commitSelected);

    m_moreButton = new QPushButton(QIcon::fromTheme(QStringLiteral("go-down")), i18nc("@action:button", "Load More"), this);
    connect(m_moreButton, &QPushButton::clicked, this, &HistoryDialog::loadMore);

    auto *top = new QWidget(this);
    auto *topLayout = new QVBoxLayout(top);
    topLayout->setContentsMargins(0, 0, 0, 0);
    topLayout->addWidget(m_commits, 1);
    topLayout->addWidget(m_moreButton, 0, Qt::AlignTrailing);

    m_details = new QLabel(this);
    m_details->setWordWrap(true);
    m_details->setTextFormat(Qt::PlainText);
    m_details->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_files = new QTreeWidget(this);
    m_files->setColumnCount(2);
    m_files->setHeaderLabels({i18nc("@title:column", "State"), i18nc("@title:column", "File")});
    m_files->setRootIsDecorated(false);
    m_files->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_files->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_files->header()->setStretchLastSection(false);
    connect(m_files, &QTreeWidget::itemSelectionChanged, this, [this] {
        m_compareButton->setEnabled(!m_busy && selectedFile());
        m_restoreButton->setEnabled(!m_busy && selectedFile());
    });

    m_compareButton = new QPushButton(QIcon::fromTheme(QStringLiteral("kdiff3"), QIcon::fromTheme(QStringLiteral("document-compare"))), i18nc("@action:button", "Compare"), this);
    m_restoreButton = new QPushButton(QIcon::fromTheme(QStringLiteral("document-revert")), i18nc("@action:button", "Restore This Version of the File…"), this);
    m_compareButton->setEnabled(false);
    m_restoreButton->setEnabled(false);
    connect(m_compareButton, &QPushButton::clicked, this, &HistoryDialog::compareSelected);
    connect(m_restoreButton, &QPushButton::clicked, this, [this] {
        restoreSelected(false);
    });
    auto *fileButtons = new QHBoxLayout;
    fileButtons->addWidget(m_compareButton);
    fileButtons->addWidget(m_restoreButton);
    fileButtons->addStretch();

    auto *bottom = new QWidget(this);
    auto *bottomLayout = new QVBoxLayout(bottom);
    bottomLayout->setContentsMargins(0, 0, 0, 0);
    bottomLayout->addWidget(m_details);
    bottomLayout->addWidget(m_files, 1);
    bottomLayout->addLayout(fileButtons);

    auto *splitter = new QSplitter(Qt::Vertical, this);
    splitter->addWidget(top);
    splitter->addWidget(bottom);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_message);
    layout->addWidget(splitter, 1);
    layout->addWidget(buttons);

    loadMore();
}

void HistoryDialog::loadMore()
{
    if (m_busy || !m_more) {
        return;
    }
    m_busy = true;
    m_moreButton->setEnabled(false);
    QList<GitCommand> commands = HistoryOperation::pageCommands(static_cast<int>(m_entries.size()), m_path, m_isFile);
    if (!m_toolsKnown) {
        commands.prepend(ExternalTools::configQuery());
    }
    GitJob *job = m_runner->run(m_root, commands);
    connect(job, &GitJob::finished, this, &HistoryDialog::pageLoaded);
}

void HistoryDialog::pageLoaded(GitJob *job)
{
    m_busy = false;
    QList<GitResult> results = job->results();
    if (!m_toolsKnown && !results.isEmpty()) {
        m_tools = ExternalTools::parseConfig(results.takeFirst());
        m_toolsKnown = true;
    }
    if (!job->succeeded() || results.size() != 2) {
        const GitResult failed = job->lastResult();
        if (failed.standardError.contains("does not have any commits")) {
            FailureTexts::show(m_message, KMessageWidget::Information, i18nc("@info", "There are no commits in this repository yet."));
        } else {
            showFailure(job);
        }
        m_more = false;
        m_moreButton->setVisible(false);
        return;
    }

    const QList<HistoryEntry> page = HistoryOperation::parsePage(results.at(0), results.at(1));
    const QLocale locale;
    for (const HistoryEntry &entry : page) {
        const QString files = entry.isMerge() ? QStringLiteral("—") : QString::number(entry.files.size());
        auto *item = new QTreeWidgetItem(m_commits, {entry.commit.subject, entry.commit.authorName, locale.toString(entry.commit.authorDate, QLocale::ShortFormat), files});
        QString tooltip = entry.commit.subject;
        if (!entry.commit.body.isEmpty()) {
            tooltip += QStringLiteral("\n\n") + entry.commit.body;
        }
        item->setToolTip(0, tooltip);
        item->setToolTip(1, entry.commit.authorEmail);
        if (entry.isMerge()) {
            item->setToolTip(3, i18nc("@info:tooltip", "A merge: it joins the changes of two branches"));
        }
        item->setTextAlignment(3, Qt::AlignTrailing | Qt::AlignVCenter);
    }
    m_entries += page;
    m_more = page.size() == HistoryOperation::pageSize;
    m_moreButton->setVisible(m_more);
    m_moreButton->setEnabled(m_more);
    if (m_commits->selectedItems().isEmpty() && m_commits->topLevelItemCount() > 0) {
        m_commits->topLevelItem(0)->setSelected(true);
    }
}

const HistoryEntry *HistoryDialog::selectedEntry() const
{
    const QList<QTreeWidgetItem *> items = m_commits->selectedItems();
    if (items.isEmpty()) {
        return nullptr;
    }
    const int row = m_commits->indexOfTopLevelItem(items.constFirst());
    return row >= 0 && row < m_entries.size() ? &m_entries.at(row) : nullptr;
}

const CommitFile *HistoryDialog::selectedFile() const
{
    const HistoryEntry *entry = selectedEntry();
    const QList<QTreeWidgetItem *> items = m_files->selectedItems();
    if (!entry || items.isEmpty()) {
        return nullptr;
    }
    const int row = m_files->indexOfTopLevelItem(items.constFirst());
    return row >= 0 && row < entry->files.size() ? &entry->files.at(row) : nullptr;
}

void HistoryDialog::commitSelected()
{
    m_files->clear();
    const HistoryEntry *entry = selectedEntry();
    if (!entry) {
        m_details->clear();
        return;
    }
    const QLocale locale;
    m_details->setText(i18nc("@info commit title, author, date, short hash",
                             "%1\nBy %2 on %3 · %4",
                             entry->commit.subject,
                             entry->commit.authorName,
                             locale.toString(entry->commit.authorDate, QLocale::LongFormat),
                             entry->commit.hash.left(10)));
    for (const CommitFile &file : entry->files) {
        const QString path = file.oldPath.isEmpty() ? file.path : i18nc("@item file name, then its old name", "%1 (renamed from %2)", file.path, file.oldPath);
        auto *item = new QTreeWidgetItem(m_files, {statusText(file.status), path});
        item->setToolTip(1, path);
    }
    if (m_files->topLevelItemCount() > 0) {
        m_files->topLevelItem(0)->setSelected(true);
    }
    const bool anyFile = m_files->topLevelItemCount() > 0;
    m_compareButton->setEnabled(anyFile && !m_busy);
    m_restoreButton->setEnabled(anyFile && !m_busy);
}

void HistoryDialog::compareSelected()
{
    const HistoryEntry *entry = selectedEntry();
    const CommitFile *file = selectedFile();
    if (!entry || !file) {
        return;
    }
    QList<QByteArray> paths{file->rawPath};
    if (!file->rawOldPath.isEmpty()) {
        paths << file->rawOldPath;
    }
    GitJob *job = m_runner->run(m_root, ExternalTools::compareInCommit(entry->commit.parents.value(0), entry->commit.hash, paths, m_tools));
    connect(job, &GitJob::finished, this, [this](GitJob *finished) {
        if (!finished->succeeded()) {
            showFailure(finished);
        }
    });
}

void HistoryDialog::restoreSelected(bool confirmed)
{
    const HistoryEntry *entry = selectedEntry();
    const CommitFile *file = selectedFile();
    if (!entry || !file || m_busy) {
        return;
    }
    if (!confirmed) {
        const auto answer = KMessageBox::questionTwoActions(this,
                                                            i18nc("@info file name, commit title, date",
                                                                  "Restore “%1” as it was in “%2” (%3)? "
                                                                  "Its current content, if any, goes to the Trash.",
                                                                  m_isFile ? m_path : file->path,
                                                                  entry->commit.subject,
                                                                  QLocale().toString(entry->commit.authorDate, QLocale::ShortFormat)),
                                                            i18nc("@title:window", "Restore This Version"),
                                                            KGuiItem(i18nc("@action:button", "Restore"), QStringLiteral("document-revert")),
                                                            KStandardGuiItem::cancel());
        if (answer != KMessageBox::PrimaryAction) {
            return;
        }
    }
    restore(*entry, *file);
}

void HistoryDialog::restore(const HistoryEntry &entry, const CommitFile &file)
{
    // A file removed by this commit comes back as it was just before.
    const QString source = file.status == 'D' ? entry.commit.parents.value(0) : entry.commit.hash;
    // In the history of one file, the version goes to the file's current name,
    // even when it had another name in that commit.
    const QString target = m_isFile ? m_path : file.path;
    const QString absoluteTarget = m_root + QLatin1Char('/') + target;

    const QStringList toTrash = QFileInfo::exists(absoluteTarget) ? QStringList{absoluteTarget} : QStringList();
    // "Ver comando" (P7) before the Trash: giving up there leaves the file in place.
    QStringList lines;
    if (!toTrash.isEmpty()) {
        lines << i18nc("@info shell comment, keep the # at the start", "# The current content goes to the KDE Trash first:") << QStringLiteral("#   ") + target;
    }
    if (target == file.path) {
        lines << HistoryOperation::restoreCommand(source, file.rawPath).displayString(m_root);
    } else {
        lines << GitCommand::automatic({QStringLiteral("cat-file"), QStringLiteral("blob"), source + QLatin1Char(':') + file.path}).displayString(m_root)
                + QStringLiteral(" > ") + shellQuote(target);
    }
    m_busy = true;
    m_restoreButton->setEnabled(false);
    const CommitFile fileCopy = file;
    CommandReview::ask(lines, m_root, [this, toTrash, source, target, absoluteTarget, fileCopy](bool run) {
        if (!run) {
            m_busy = false;
            m_restoreButton->setEnabled(selectedFile());
            return;
        }
        restoreAfterReview(toTrash, source, target, absoluteTarget, fileCopy);
    });
}

void HistoryDialog::restoreAfterReview(const QStringList &toTrash, const QString &source, const QString &target, const QString &absoluteTarget, const CommitFile &file)
{
    moveToTrash(toTrash, this, [this, source, target, absoluteTarget, file](bool ok, const QString &error) {
        if (!ok) {
            m_busy = false;
            FailureTexts::show(m_message, KMessageWidget::Error, i18nc("@info", "The current file could not be moved to the Trash, so nothing was restored."), error);
            return;
        }
        auto done = [this](bool restored, const QString &details) {
            m_busy = false;
            m_restoreButton->setEnabled(selectedFile());
            if (restored) {
                FailureTexts::show(m_message,
                                   KMessageWidget::Positive,
                                   i18nc("@info", "Version restored. It shows as a pending change, which can still be discarded."));
                Q_EMIT repositoryChanged();
            } else {
                FailureTexts::show(m_message, KMessageWidget::Error, i18nc("@info", "The version could not be restored."), details);
            }
        };
        if (target == file.path) {
            GitJob *job = m_runner->run(m_root, HistoryOperation::restoreCommand(source, file.rawPath).approved());
            connect(job, &GitJob::finished, this, [done](GitJob *finished) {
                done(finished->succeeded(), QString::fromUtf8(finished->lastResult().standardError));
            });
            return;
        }
        // Another name back then: the content of that version, written under the current name.
        GitJob *job = m_runner->run(m_root, GitCommand::automatic({QStringLiteral("cat-file"), QStringLiteral("blob"), source + QLatin1Char(':') + file.path}));
        connect(job, &GitJob::finished, this, [done, absoluteTarget](GitJob *finished) {
            if (!finished->succeeded()) {
                done(false, QString::fromUtf8(finished->lastResult().standardError));
                return;
            }
            QSaveFile output(absoluteTarget);
            const QByteArray content = finished->lastResult().standardOutput;
            const bool written = output.open(QIODevice::WriteOnly) && output.write(content) == content.size() && output.commit();
            done(written, output.errorString());
        });
    });
}

void HistoryDialog::showFailure(GitJob *job)
{
    const GitResult failed = job->lastResult();
    GitResult asFailure = failed;
    asFailure.ok = false;
    FailureTexts::show(m_message, KMessageWidget::Error, FailureTexts::forFailure(classifyFailure(asFailure)), QString::fromUtf8(failed.standardError));
}

bool HistoryDialog::isBusy() const
{
    return m_busy;
}

int HistoryDialog::commitCount() const
{
    return static_cast<int>(m_entries.size());
}

bool HistoryDialog::canLoadMore() const
{
    return m_more;
}

void HistoryDialog::selectCommit(int row)
{
    m_commits->clearSelection();
    if (row >= 0 && row < m_commits->topLevelItemCount()) {
        m_commits->topLevelItem(row)->setSelected(true);
    }
}

QStringList HistoryDialog::selectedCommitFiles() const
{
    QStringList paths;
    if (const HistoryEntry *entry = selectedEntry()) {
        for (const CommitFile &file : entry->files) {
            paths << file.path;
        }
    }
    return paths;
}

QString HistoryDialog::messageText() const
{
    return m_message->isHidden() ? QString() : m_message->text();
}

} // namespace Waypoint
