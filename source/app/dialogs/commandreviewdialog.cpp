#include "commandreviewdialog.h"

#include "window/terminal.h"

#include <KLocalizedString>

#include <QApplication>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFontDatabase>
#include <QIcon>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include <memory>

namespace Waypoint
{

CommandReviewDialog::CommandReviewDialog(const QStringList &commandLines, const QString &folder, QWidget *parent)
    : QDialog(parent)
    , m_folder(folder)
{
    setWindowTitle(i18nc("@title:window", "Show Commands"));

    auto *intro = new QLabel(i18nc("@info",
                                   "Br Waypoint is about to run these commands. Run them here, or copy them to run them yourself in a terminal."),
                             this);
    intro->setWordWrap(true);

    m_text = new QPlainTextEdit(this);
    m_text->setReadOnly(true);
    m_text->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_text->setPlainText(commandLines.join(QLatin1Char('\n')));

    auto *buttons = new QDialogButtonBox(this);
    QPushButton *run = buttons->addButton(i18nc("@action:button", "Run"), QDialogButtonBox::AcceptRole);
    run->setIcon(QIcon::fromTheme(QStringLiteral("system-run")));
    run->setDefault(true);
    QPushButton *copy = buttons->addButton(i18nc("@action:button", "Copy"), QDialogButtonBox::ActionRole);
    copy->setIcon(QIcon::fromTheme(QStringLiteral("edit-copy")));
    QPushButton *terminal = buttons->addButton(i18nc("@action:button", "Open Terminal Here"), QDialogButtonBox::ActionRole);
    terminal->setIcon(QIcon::fromTheme(QStringLiteral("utilities-terminal")));
    terminal->setVisible(!folder.isEmpty() && QFileInfo(folder).isDir());
    buttons->addButton(QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(copy, &QPushButton::clicked, this, &CommandReviewDialog::copyCommands);
    connect(terminal, &QPushButton::clicked, this, [this] {
        openTerminal(m_folder, this);
    });

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(intro);
    layout->addWidget(m_text, 1);
    layout->addWidget(buttons);
    resize(720, 300);
}

QString CommandReviewDialog::commandText() const
{
    return m_text->toPlainText();
}

void CommandReviewDialog::copyCommands()
{
    QApplication::clipboard()->setText(m_text->toPlainText() + QLatin1Char('\n'));
}

ReviewGate::ReviewGate(QWidget *window)
    : m_window(window)
{
}

void ReviewGate::review(const QStringList &commandLines, const QString &folder, const Decision &decide)
{
    // On top of the dialog in use, if any (Enviar, Receber...).
    QWidget *parent = QApplication::activeModalWidget();
    if (!parent) {
        parent = m_window;
    }
    auto *dialog = new CommandReviewDialog(commandLines, folder, parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    auto decided = std::make_shared<bool>(false);
    QObject::connect(dialog, &QDialog::finished, dialog, [decide, decided](int result) {
        if (!*decided) {
            *decided = true;
            decide(result == QDialog::Accepted);
        }
    });
    // Closed together with its window: nothing runs.
    QObject::connect(dialog, &QObject::destroyed, [decide, decided] {
        if (!*decided) {
            *decided = true;
            decide(false);
        }
    });
    dialog->open();
}

} // namespace Waypoint
