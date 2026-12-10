#pragma once

#include "translationcatalog.h"

#include <QDialog>

class QComboBox;

namespace Waypoint
{

/**
 * Settings → Application Language (specs.md, seção 10.2): lists every
 * language found in the locales folders by its native name. The choice
 * takes effect the next time the app starts.
 */
class LanguageDialog : public QDialog
{
    Q_OBJECT

public:
    explicit LanguageDialog(const TranslationCatalogResult &catalog, QWidget *parent = nullptr);

    /// Language codes offered, in order; an empty code is "System default".
    QStringList offeredCodes() const;

private:
    void save();

    QComboBox *m_languages = nullptr;
};

} // namespace Waypoint
