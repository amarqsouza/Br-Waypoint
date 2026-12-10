#pragma once

#include "operations/receiveflow.h"

#include <QDialog>

class KMessageWidget;
class QLabel;
class QProgressBar;
class QPushButton;
class QRadioButton;

namespace Waypoint
{

class GitRunner;

/**
 * "Receber" (specs.md, seção 7.4): fetches and merges what the server has,
 * with progress and Cancel. Conflicts go to the conflicts screen.
 */
class ReceiveDialog : public QDialog
{
    Q_OBJECT

public:
    ReceiveDialog(GitRunner *runner, const QString &repositoryRoot, QWidget *parent = nullptr);

    /// Starts receiving; @p joinUnrelated after the user agreed to join.
    void start(bool joinUnrelated = false);
    /// Advanced mode (seções 6.4 e 7.4): merge or rebase is chosen before starting.
    void showStrategyChoice();
    void setStrategy(ReceiveFlow::Strategy strategy);
    ReceiveFlow::Strategy strategy() const;

    bool isBusy() const;
    QString messageText() const;
    ReceiveResult::Outcome lastOutcome() const;
    bool isConnectOffered() const;
    bool isIdentitiesOffered() const;

Q_SIGNALS:
    void repositoryChanged();
    /// The merge stopped with conflicts: open the conflicts screen.
    void conflictsRequested();
    void connectRequested();
    void identitiesRequested();

protected:
    void reject() override;

private:
    void finished(const ReceiveResult &result);

    ReceiveFlow *m_flow;
    KMessageWidget *m_message = nullptr;
    QLabel *m_phase = nullptr;
    QProgressBar *m_progress = nullptr;
    QPushButton *m_joinButton = nullptr;
    QWidget *m_strategyBox = nullptr;
    QRadioButton *m_merge = nullptr;
    QRadioButton *m_rebase = nullptr;
    QPushButton *m_startButton = nullptr;
    QPushButton *m_conflictsButton = nullptr;
    QPushButton *m_retryButton = nullptr;
    QPushButton *m_connectButton = nullptr;
    QPushButton *m_identitiesButton = nullptr;
    QPushButton *m_stopButton = nullptr;
    QPushButton *m_closeButton = nullptr;
    ReceiveResult::Outcome m_outcome = ReceiveResult::Outcome::Failed;
};

} // namespace Waypoint
