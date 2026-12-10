#include "repositoryscandialog.h"

#include "sidebar/repositorylist.h"
#include "sidebar/repositoryscanner.h"

#include <KConfigGroup>
#include <KLocalizedString>
#include <KSharedConfig>
#include <KUrlRequester>

#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QFormLayout>
#include <QLabel>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QThread>
#include <QVBoxLayout>

#include <algorithm>

namespace Waypoint
{

namespace
{
constexpr int defaultDepth = 3;
constexpr int maxDepth = 8;

KConfigGroup settings()
{
    return KSharedConfig::openConfig()->group(QStringLiteral("Repositories"));
}

QString defaultFolder()
{
    for (const QString &name : {QStringLiteral("Projetos"), QStringLiteral("Projects")}) {
        const QString candidate = QDir::home().filePath(name);
        if (QDir(candidate).exists()) {
            return candidate;
        }
    }
    return QDir::homePath();
}
} // namespace

int RepositoryScanDialog::savedDepth()
{
    return std::clamp(settings().readEntry("ScanDepth", defaultDepth), 1, maxDepth);
}

RepositoryScanDialog::RepositoryScanDialog(RepositoryList *list, QWidget *parent)
    : QDialog(parent)
    , m_list(list)
{
    setWindowTitle(i18nc("@title:window", "Find Repositories"));

    m_folder = new KUrlRequester(QUrl::fromLocalFile(defaultFolder()), this);
    m_folder->setMode(KFile::Directory | KFile::ExistingOnly | KFile::LocalOnly);

    m_depth = new QSpinBox(this);
    m_depth->setRange(1, maxDepth);
    m_depth->setValue(savedDepth());
    m_depth->setToolTip(i18nc("@info:tooltip", "How many levels of folders below the chosen one are searched"));

    m_findButton = new QPushButton(QIcon::fromTheme(QStringLiteral("edit-find")), i18nc("@action:button", "Find"), this);
    connect(m_findButton, &QPushButton::clicked, this, &RepositoryScanDialog::startScan);

    auto *form = new QFormLayout;
    form->addRow(i18nc("@label:chooser", "Folder:"), m_folder);
    form->addRow(i18nc("@label:spinbox", "Depth:"), m_depth);

    m_state = new QLabel(this);
    m_state->setWordWrap(true);
    m_busy = new QProgressBar(this);
    m_busy->setRange(0, 0); // no known end
    m_busy->hide();

    m_results = new QListWidget(this);

    m_buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    m_pinButton = m_buttons->addButton(i18nc("@action:button", "Pin Checked"), QDialogButtonBox::AcceptRole);
    m_pinButton->setIcon(QIcon::fromTheme(QStringLiteral("window-pin")));
    m_pinButton->setEnabled(false);
    connect(m_buttons, &QDialogButtonBox::accepted, this, &RepositoryScanDialog::pinChecked);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(m_findButton, 0, Qt::AlignTrailing);
    layout->addWidget(m_state);
    layout->addWidget(m_busy);
    layout->addWidget(m_results, 1);
    layout->addWidget(m_buttons);
}

RepositoryScanDialog::~RepositoryScanDialog()
{
    stopScan();
}

void RepositoryScanDialog::stopScan()
{
    if (m_thread) {
        m_cancel = true;
        m_thread->wait();
        delete m_thread;
        m_thread = nullptr;
    }
}

void RepositoryScanDialog::startScan()
{
    stopScan();
    const QString folder = m_folder->url().toLocalFile();
    const int depth = m_depth->value();
    KConfigGroup group = settings();
    group.writeEntry("ScanDepth", depth);

    m_results->clear();
    m_pinButton->setEnabled(false);
    m_findButton->setEnabled(false);
    m_busy->show();
    m_state->setText(i18nc("@info", "Searching…"));
    m_cancel = false;

    // The search reads many folders: it runs in a thread, never in the window's.
    QPointer<RepositoryScanDialog> dialog(this);
    m_thread = QThread::create([dialog, folder, depth, cancel = &m_cancel] {
        const QStringList found = findRepositories(folder, depth, cancel);
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [dialog, found] {
                if (dialog) {
                    dialog->scanFinished(found);
                }
            },
            Qt::QueuedConnection);
    });
    m_thread->start();
}

void RepositoryScanDialog::scanFinished(const QStringList &found)
{
    m_busy->hide();
    m_findButton->setEnabled(true);
    if (found.isEmpty()) {
        m_state->setText(i18nc("@info", "No repositories found in this folder."));
        return;
    }
    m_state->setText(i18ncp("@info", "%1 repository found. The checked ones will be pinned.", "%1 repositories found. The checked ones will be pinned.", static_cast<int>(found.size())));
    for (const QString &root : found) {
        auto *item = new QListWidgetItem(QIcon::fromTheme(QStringLiteral("folder-git"), QIcon::fromTheme(QStringLiteral("folder"))), root, m_results);
        item->setData(Qt::UserRole, root);
        if (m_list->isPinned(root)) {
            item->setText(i18nc("@item folder path, then a note", "%1 (already pinned)", root));
            item->setFlags(item->flags() & ~Qt::ItemIsEnabled);
            item->setCheckState(Qt::Checked);
        } else {
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(Qt::Checked);
        }
    }
    m_pinButton->setEnabled(true);
}

void RepositoryScanDialog::pinChecked()
{
    QStringList roots;
    for (int row = 0; row < m_results->count(); ++row) {
        const QListWidgetItem *item = m_results->item(row);
        if (item->checkState() == Qt::Checked && (item->flags() & Qt::ItemIsEnabled)) {
            roots.append(item->data(Qt::UserRole).toString());
        }
    }
    m_list->pinAll(roots);
    accept();
}

} // namespace Waypoint
