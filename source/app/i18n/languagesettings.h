#pragma once

#include <QString>

namespace Waypoint
{

struct TranslationCatalogResult;

/**
 * Language chosen by the user in the app (specs.md, seção 10.2). It is saved
 * in the app settings and takes effect the next time the app starts.
 */
namespace LanguageSettings
{
/// Code of the chosen language; empty means "follow the system".
QString configured();
void setConfigured(const QString &code);

/**
 * Applies the chosen language, when it is still available. Call once, after
 * the catalog is registered and before the first i18n() call.
 */
void apply(const TranslationCatalogResult &catalog);
} // namespace LanguageSettings

} // namespace Waypoint
