#include "languagesettings.h"

#include "translationcatalog.h"

#include <KConfigGroup>
#include <KLocalizedString>
#include <KSharedConfig>

namespace Waypoint::LanguageSettings
{

namespace
{
KConfigGroup generalGroup()
{
    return KSharedConfig::openConfig()->group(QStringLiteral("General"));
}
} // namespace

QString configured()
{
    return generalGroup().readEntry("Language", QString());
}

void setConfigured(const QString &code)
{
    KConfigGroup group = generalGroup();
    if (code.isEmpty()) {
        group.deleteEntry("Language");
    } else {
        group.writeEntry("Language", code);
    }
    group.sync();
}

void apply(const TranslationCatalogResult &catalog)
{
    const QString code = configured();
    if (code.isEmpty()) {
        return;
    }
    // A translation that was removed since it was chosen: follow the system.
    if (code != QLatin1String("en") && !catalog.hasLanguage(code)) {
        return;
    }

    // KI18n calls the source language "en_US"; a plain "en" would fall
    // through to the next language in the list, the system one.
    const QString language = code == QLatin1String("en") ? QStringLiteral("en_US") : code;
    KLocalizedString::setLanguages({language});

    // Child processes, such as KIO workers, read LANGUAGE.
    QByteArray value = language.toUtf8();
    const QByteArray current = qgetenv("LANGUAGE");
    if (!current.isEmpty()) {
        value += ':' + current;
    }
    qputenv("LANGUAGE", value);
}

} // namespace Waypoint::LanguageSettings
