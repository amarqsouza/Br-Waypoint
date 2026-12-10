#include "statecolors.h"

#include <KColorScheme>
#include <KLocalizedString>

namespace Waypoint::StateColors
{

QColor foreground(FileState state, QPalette::ColorGroup group)
{
    // Constructed on every call: the scheme follows the color scheme that is
    // active now, chosen in the app or by the system.
    const KColorScheme scheme(group, KColorScheme::View);
    switch (state) {
    case FileState::New:
        return scheme.foreground(KColorScheme::PositiveText).color();
    case FileState::Modified:
        return scheme.foreground(KColorScheme::NeutralText).color();
    case FileState::Removed:
    case FileState::Conflicted:
        return scheme.foreground(KColorScheme::NegativeText).color();
    case FileState::Ignored:
        return scheme.foreground(KColorScheme::InactiveText).color();
    }
    return scheme.foreground(KColorScheme::NormalText).color();
}

QString letter(FileState state)
{
    switch (state) {
    case FileState::New:
        return i18nc("@item one-letter marker for a new file", "N");
    case FileState::Modified:
        return i18nc("@item one-letter marker for a modified file", "M");
    case FileState::Removed:
        return i18nc("@item one-letter marker for a removed file", "D");
    case FileState::Conflicted:
        return i18nc("@item one-letter marker for a file in conflict", "C");
    case FileState::Ignored:
        return i18nc("@item one-letter marker for an ignored file", "I");
    }
    return {};
}

QString description(FileState state)
{
    switch (state) {
    case FileState::New:
        return i18nc("@item file state", "New");
    case FileState::Modified:
        return i18nc("@item file state", "Modified");
    case FileState::Removed:
        return i18nc("@item file state", "Removed");
    case FileState::Conflicted:
        return i18nc("@item file state", "In conflict");
    case FileState::Ignored:
        return i18nc("@item file state", "Ignored");
    }
    return {};
}

} // namespace Waypoint::StateColors
