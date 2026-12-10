#include "languagedialog.h"

#include "languagesettings.h"

#include <KLocalizedString>
#include <KMessageWidget>

#include <QCollator>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QVBoxLayout>

#include <algorithm>

namespace Waypoint
{

LanguageDialog::LanguageDialog(const TranslationCatalogResult &catalog, QWidget *parent)
    : QDialog(parent)
    , m_languages(new QComboBox(this))
{
    setWindowTitle(i18nc("@title:window", "Application Language"));

    // English is the source language and is always available.
    QList<QPair<QString, QString>> entries{{TranslationCatalog::nativeName(QStringLiteral("en")), QStringLiteral("en")}};
    for (const TranslationLanguage &language : catalog.languages) {
        if (language.code != QLatin1String("en")) {
            entries.append({TranslationCatalog::nativeName(language.code), language.code});
        }
    }
    QCollator collator;
    std::sort(entries.begin(), entries.end(), [&collator](const auto &a, const auto &b) {
        return collator.compare(a.first, b.first) < 0;
    });

    m_languages->addItem(i18nc("@item:inlistbox language", "System default"), QString());
    for (const auto &[name, code] : std::as_const(entries)) {
        m_languages->addItem(name, code);
    }
    const int current = m_languages->findData(LanguageSettings::configured());
    m_languages->setCurrentIndex(current >= 0 ? current : 0);

    auto *layout = new QVBoxLayout(this);

    if (!catalog.problems.isEmpty()) {
        QStringList files;
        QStringList details;
        for (const TranslationProblem &problem : catalog.problems) {
            files.append(problem.file);
            details.append(QStringLiteral("%1: %2").arg(problem.file, problem.detail));
        }
        auto *warning = new KMessageWidget(this);
        warning->setMessageType(KMessageWidget::Warning);
        warning->setCloseButtonVisible(false);
        warning->setWordWrap(true);
        warning->setText(i18ncp("@info",
                                "A translation file could not be loaded and was ignored: %2",
                                "%1 translation files could not be loaded and were ignored: %2",
                                static_cast<int>(catalog.problems.size()),
                                files.join(QStringLiteral(", "))));
        warning->setToolTip(details.join(QLatin1Char('\n')));
        layout->addWidget(warning);
    }

    auto *form = new QFormLayout;
    form->addRow(i18nc("@label:listbox", "Language:"), m_languages);
    layout->addLayout(form);

    auto *note = new QLabel(i18nc("@info", "The new language takes effect the next time Br Waypoint starts."), this);
    note->setWordWrap(true);
    layout->addWidget(note);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        save();
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

QStringList LanguageDialog::offeredCodes() const
{
    QStringList codes;
    for (int i = 0; i < m_languages->count(); ++i) {
        codes.append(m_languages->itemData(i).toString());
    }
    return codes;
}

void LanguageDialog::save()
{
    LanguageSettings::setConfigured(m_languages->currentData().toString());
}

} // namespace Waypoint
