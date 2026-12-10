#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace Waypoint
{

struct TranslationLanguage {
    QString code; ///< e.g. "pt_BR"
    QString sourceFile; ///< the .mo or .po this language was taken from
};

struct TranslationProblem {
    QString file;
    QString detail;
};

struct TranslationCatalogResult {
    /// Directory with <code>/LC_MESSAGES/<domain>.mo for every language found;
    /// this is the directory registered with KI18n.
    QString catalogDir;
    /// Languages found, sorted by code. English, the source language, is not listed.
    QList<TranslationLanguage> languages;
    /// Files that were found but ignored, such as an invalid .po.
    QList<TranslationProblem> problems;

    bool hasLanguage(const QString &code) const;
};

/**
 * Finds translations without recompiling the app (specs.md, seção 10.2).
 *
 * Each search directory holds one folder per language code, with either a
 * compiled <code>/LC_MESSAGES/<domain>.mo or a text <code>/<domain>.po. The
 * first directory that has a usable translation for a code wins. A .po is
 * compiled with msgfmt when there is no .mo or when the .po is newer. Every
 * result is gathered in a cache directory, because KI18n takes a single
 * custom directory per domain.
 *
 * Nothing here calls i18n(): this runs before the catalog is registered.
 */
class TranslationCatalog
{
public:
    static QString domain();

    /// The user folder first, then the folder installed with the app:
    /// ~/.local/share/br-waypoint/locales and <prefix>/locales.
    static QStringList defaultSearchDirs();
    /// ~/.cache/br-waypoint/locales
    static QString defaultCacheDir();

    static bool isValidLanguageCode(const QString &code);
    /// Native name of the language, e.g. "Deutsch", "日本語", "Português (Brasil)".
    static QString nativeName(const QString &code);

    static TranslationCatalogResult prepare(const QStringList &searchDirs,
                                            const QString &cacheDir,
                                            const QString &domain = TranslationCatalog::domain(),
                                            const QString &msgfmt = QStringLiteral("msgfmt"));
};

} // namespace Waypoint
