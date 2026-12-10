#pragma once

#include "operations/identity.h"
#include "operations/receiveflow.h"
#include "operations/sendflow.h"
#include "parsers/statusparser.h"

#include <QDialog>
#include <QPointer>

class KMessageWidget;
class QCheckBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QStackedWidget;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;
class QWidget;

namespace Waypoint
{

class GitJob;
class GitRunner;

/**
 * "Enviar" (specs.md, seção 7.3), in two steps:
 *  1. describe the commit and choose the files (all checked; warnings for
 *     large files and names that look like secrets; name and e-mail when
 *     missing), then "Avançar" records it;
 *  2. "Enviar" fetches, compares with the server and sends, with progress
 *     and Cancel; or "Enviar depois"; or "Corrigir descrição".
 */
class SendDialog : public QDialog
{
    Q_OBJECT

public:
    SendDialog(GitRunner *runner, const QString &repositoryRoot, QWidget *parent = nullptr);
    ~SendDialog() override;

    /// "Avançar" of step 1.
    void advance();
    /// "Enviar" (or "Tentar de novo") of step 2.
    void startSending();
    void setSendRightAway(bool sendRightAway);
    /// Advanced mode (seção 6.4): the checks are the staging area. Reads the files again.
    void setAdvancedMode(bool advanced);
    bool isAdvancedMode() const;

    /// For the tests.
    bool isLoading() const;
    bool isBusy() const;
    bool canAdvance() const;
    bool isOnSendStep() const;
    bool isIdentityAsked() const;
    QPlainTextEdit *descriptionEdit() const;
    QTreeWidget *fileList() const;
    QLineEdit *nameEdit() const;
    QLineEdit *emailEdit() const;
    QString titleCounterText() const;
    QString sizeWarningText() const;
    bool isSizeWarningVisible() const;
    QString secretWarningText() const;
    bool isSecretWarningVisible() const;
    QString describeMessageText() const;
    QString sendMessageText() const;
    bool isSent() const;
    bool isConnectOffered() const;
    bool isIdentitiesOffered() const;

Q_SIGNALS:
    /// Something was recorded, corrected, undone or sent: the views read the state again.
    void repositoryChanged();
    /// "Receber e tentar de novo" stopped with conflicts: open the conflicts screen.
    void conflictsRequested();
    /// No server yet: "Conectar a um servidor" (seção 9).
    void connectRequested();
    /// Authentication failed, or the repository was not found: "Abrir Identidades e conexão".
    void identitiesRequested();

protected:
    void reject() override;

private:
    QWidget *buildDescribeStep();
    QWidget *buildSendStep();
    void load(const QString &uncheck = QString());
    void loaded(GitJob *job, const QString &uncheck);
    void populate(const RepositoryStatus &status, const QString &uncheck);
    void updateDescribeState();
    void updateWarnings();
    void setAllChecked(bool checked);
    void uncheckWhere(const std::function<bool(QTreeWidgetItem *)> &condition);
    void fileToggled(QTreeWidgetItem *item, int column);
    /// Advanced mode: `git add` or `git reset` of @p items, then the list again.
    void changeStaging(const QList<QTreeWidgetItem *> &items, bool stage);
    QList<QTreeWidgetItem *> checkedItems() const;
    void commit();
    void commitFinished(GitJob *job);

    void showSendStep(bool justRecorded);
    void sendPrepared(const SendTarget &target, const QList<SendWarning> &warnings);
    void sendFinished(const SendResult &result);
    void sendProgress(int percent, const QString &phase);
    void setSendBusy(bool busy, const QString &phase = QString());
    void checkCanCorrect();
    void correctDescription();
    void undoLastCommit();
    void receiveAndRetry(bool joinUnrelated);
    void received(const ReceiveResult &result);

    GitRunner *m_runner;
    QString m_root;
    SendFlow *m_flow = nullptr;
    ReceiveFlow *m_receiveFlow = nullptr;

    QStackedWidget *m_steps = nullptr;

    // Step 1
    KMessageWidget *m_describeMessage = nullptr;
    QPlainTextEdit *m_description = nullptr;
    QLabel *m_titleCounter = nullptr;
    QToolButton *m_detailsToggle = nullptr;
    QWidget *m_filesBox = nullptr;
    QTreeWidget *m_files = nullptr;
    QLabel *m_checkedCount = nullptr;
    KMessageWidget *m_sizeWarning = nullptr;
    KMessageWidget *m_secretWarning = nullptr;
    QWidget *m_identityBox = nullptr;
    QLineEdit *m_name = nullptr;
    QLineEdit *m_email = nullptr;
    QCheckBox *m_sendRightAway = nullptr;
    QPushButton *m_advanceButton = nullptr;
    QPushButton *m_cancelButton = nullptr;

    // Step 2
    QLabel *m_sendTitle = nullptr;
    KMessageWidget *m_sendMessage = nullptr;
    QLabel *m_destination = nullptr;
    KMessageWidget *m_historyWarning = nullptr;
    QLabel *m_phase = nullptr;
    QProgressBar *m_progress = nullptr;
    QPushButton *m_sendButton = nullptr;
    QPushButton *m_laterButton = nullptr;
    QPushButton *m_correctButton = nullptr;
    QPushButton *m_undoButton = nullptr;
    QPushButton *m_receiveButton = nullptr;
    QPushButton *m_joinButton = nullptr;
    QPushButton *m_connectButton = nullptr;
    QPushButton *m_identitiesButton = nullptr;
    QPushButton *m_stopButton = nullptr;
    QPushButton *m_closeButton = nullptr;

    bool m_loading = false;
    bool m_busy = false;
    bool m_initial = false;
    bool m_advanced = false;
    KMessageWidget *m_stagingNote = nullptr;
    bool m_hasConflicts = false;
    bool m_identityNeeded = false;
    bool m_confirmPending = false;
    bool m_sent = false;
    bool m_sendWhenRecorded = false;
    QString m_refusedFile;
};

} // namespace Waypoint
