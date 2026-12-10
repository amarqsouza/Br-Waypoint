#pragma once

#include <QDialog>
#include <QPointer>
#include <QStringList>

#include <atomic>

class KUrlRequester;
class QDialogButtonBox;
class QLabel;
class QListWidget;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QThread;

namespace Waypoint
{

class RepositoryList;

/**
 * "Procurar repositórios em uma pasta…" (specs.md, seção 6.1): looks for
 * repositories under a folder, down to a depth the user picks, without
 * blocking the window, and pins the ones the user keeps checked.
 */
class RepositoryScanDialog : public QDialog
{
    Q_OBJECT

public:
    explicit RepositoryScanDialog(RepositoryList *list, QWidget *parent = nullptr);
    ~RepositoryScanDialog() override;

    /// Default depth, saved in the settings.
    static int savedDepth();

private:
    void startScan();
    void scanFinished(const QStringList &found);
    void pinChecked();
    void stopScan();

    RepositoryList *m_list;
    KUrlRequester *m_folder = nullptr;
    QSpinBox *m_depth = nullptr;
    QPushButton *m_findButton = nullptr;
    QLabel *m_state = nullptr;
    QProgressBar *m_busy = nullptr;
    QListWidget *m_results = nullptr;
    QDialogButtonBox *m_buttons = nullptr;
    QPushButton *m_pinButton = nullptr;

    QThread *m_thread = nullptr;
    std::atomic<bool> m_cancel{false};
};

} // namespace Waypoint
