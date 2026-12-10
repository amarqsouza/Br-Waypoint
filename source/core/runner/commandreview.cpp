#include "commandreview.h"

namespace Waypoint
{

namespace
{
CommandReview *s_current = nullptr;
}

CommandReview::~CommandReview()
{
    if (s_current == this) {
        s_current = nullptr;
    }
}

CommandReview *CommandReview::current()
{
    return s_current;
}

void CommandReview::setCurrent(CommandReview *review)
{
    s_current = review;
}

void CommandReview::ask(const QStringList &commandLines, const QString &folder, const Decision &decide)
{
    if (!s_current) {
        decide(true);
        return;
    }
    s_current->review(commandLines, folder, decide);
}

} // namespace Waypoint
