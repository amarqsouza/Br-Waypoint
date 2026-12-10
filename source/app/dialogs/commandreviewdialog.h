#pragma once

#include "runner/commandreview.h"

#include <QDialog>
#include <QPointer>

class QPlainTextEdit;
class QPushButton;

namespace Waypoint
{

/**
 * "Ver comando" (specs.md, P7 e seção 7.9): the commands of the next
 * action, ready to copy, before they run.
 */
class CommandReviewDialog : public QDialog
{
    Q_OBJECT

public:
    CommandReviewDialog(const QStringList &commandLines, const QString &folder, QWidget *parent = nullptr);

    QString commandText() const;
    void copyCommands();

private:
    QString m_folder;
    QPlainTextEdit *m_text = nullptr;
};

/**
 * The CommandReview installed while "Ver comando" is on: each action waits
 * for a CommandReviewDialog, on top of the window or dialog in use.
 */
class ReviewGate : public CommandReview
{
public:
    explicit ReviewGate(QWidget *window);

    void review(const QStringList &commandLines, const QString &folder, const Decision &decide) override;

private:
    QPointer<QWidget> m_window;
};

} // namespace Waypoint
