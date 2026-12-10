#pragma once

#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>

class QWidget;

namespace Waypoint
{

class GitJob;
class GitRunner;

/**
 * "Desfazer último registro" (specs.md, seção 7.7): only while the commit is
 * not on a server; after a confirmation, its changes go back to pending.
 * Nothing is deleted. Deletes itself when done.
 */
class UndoLastCommit : public QObject
{
    Q_OBJECT

public:
    /// @p done receives true when the commit was undone.
    static void start(GitRunner *runner, const QString &repositoryRoot, QWidget *parent, std::function<void(bool undone)> done = {});

private:
    UndoLastCommit(GitRunner *runner, const QString &repositoryRoot, QWidget *parent, std::function<void(bool)> done);

    void checked(GitJob *job);
    void parentChecked(GitJob *job);
    void finished(GitJob *job);
    void end(bool undone);

    QPointer<GitRunner> m_runner;
    QString m_root;
    QPointer<QWidget> m_parent;
    std::function<void(bool)> m_done;
};

} // namespace Waypoint
