#pragma once

#include <QColor>
#include <QPalette>
#include <QString>

namespace Waypoint
{

/** Visual state of a file in a repository (specs.md, seção 6.1). */
enum class FileState {
    New,
    Modified,
    Removed,
    Conflicted,
    Ignored,
};

/**
 * Colors and markers for each file state (specs.md, seção 6.5).
 *
 * No fixed colors: every color is a KDE semantic role, read from the active
 * color scheme at the time of the call. Code that paints with these colors
 * must ask again on QEvent::PaletteChange / ApplicationPaletteChange, so the
 * light, dark and system schemes switch live.
 *
 * Color is never the only cue: every state also has a letter.
 */
namespace StateColors
{
/// Text color for @p state: PositiveText, NeutralText, NegativeText or InactiveText.
QColor foreground(FileState state, QPalette::ColorGroup group = QPalette::Active);
/// One-letter marker shown next to the file, translated.
QString letter(FileState state);
/// Short description of the state, translated.
QString description(FileState state);
} // namespace StateColors

} // namespace Waypoint
