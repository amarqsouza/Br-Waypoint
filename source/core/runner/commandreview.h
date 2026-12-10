#pragma once

#include <QString>
#include <QStringList>

#include <functional>

namespace Waypoint
{

/**
 * "Ver comando" (specs.md, P7 e seção 7.9): while it is on, every action of
 * the user that writes to a repository or talks to a server waits here
 * before running, so the user sees the commands, ready to copy, and decides.
 * Automatic commands never wait. The interface installs the implementation.
 */
class CommandReview
{
public:
    using Decision = std::function<void(bool run)>;

    virtual ~CommandReview();

    /**
     * Shows @p commandLines (as displayString() writes them) and calls
     * @p decide exactly once: true to run, false to give up.
     * @p folder is where they run, for "Abrir terminal aqui".
     */
    virtual void review(const QStringList &commandLines, const QString &folder, const Decision &decide) = 0;

    /// The review in use, or nullptr when "Ver comando" is off.
    static CommandReview *current();
    static void setCurrent(CommandReview *review);

    /**
     * For flows that do something before git runs (the Trash, P8): asks
     * first, then the flow runs its commands approved(). Decides true at
     * once when "Ver comando" is off.
     */
    static void ask(const QStringList &commandLines, const QString &folder, const Decision &decide);
};

} // namespace Waypoint
