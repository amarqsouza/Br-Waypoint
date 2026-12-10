#pragma once

#include <QDialog>

class KMessageWidget;
class QLineEdit;
class QPushButton;

namespace Waypoint
{

class GitRunner;

/**
 * The first-use assistant (specs.md, seção 8.1): asks for the name and the
 * e-mail and saves them in the global user.name and user.email.
 */
class FirstUseDialog : public QDialog
{
    Q_OBJECT

public:
    FirstUseDialog(GitRunner *runner, QWidget *parent = nullptr);

    QLineEdit *nameEdit() const;
    QLineEdit *emailEdit() const;
    void save();
    QString messageText() const;

Q_SIGNALS:
    /// "Identidades e conexão", for the SSH keys and the rest.
    void identitiesRequested();

private:
    void check();

    GitRunner *m_runner;
    QLineEdit *m_name = nullptr;
    QLineEdit *m_email = nullptr;
    KMessageWidget *m_message = nullptr;
    QPushButton *m_saveButton = nullptr;
};

} // namespace Waypoint
