#include "advancedmode.h"

#include <KConfigGroup>
#include <KLocalizedString>
#include <KSharedConfig>

namespace Waypoint
{

namespace
{
KConfigGroup settings()
{
    return KSharedConfig::openConfig()->group(QStringLiteral("General"));
}
} // namespace

AdvancedMode::AdvancedMode(QObject *parent)
    : QObject(parent)
    , m_on(settings().readEntry("AdvancedMode", false))
{
}

AdvancedMode *AdvancedMode::instance()
{
    static AdvancedMode mode;
    return &mode;
}

bool AdvancedMode::isOn() const
{
    return m_on;
}

void AdvancedMode::setOn(bool on)
{
    if (m_on == on) {
        return;
    }
    m_on = on;
    KConfigGroup group = settings();
    group.writeEntry("AdvancedMode", on);
    group.sync();
    Q_EMIT changed(on);
}

QString AdvancedMode::withGitTerm(const QString &text, const QString &term)
{
    if (!instance()->isOn() || term.isEmpty()) {
        return text;
    }
    QString plain = text;
    plain.remove(QLatin1Char('&'));
    plain.remove(QStringLiteral("…"));
    if (plain.trimmed().compare(term, Qt::CaseInsensitive) == 0) {
        return text;
    }
    return i18nc("@action text of the app, then Git's own term in parentheses", "%1 (%2)", text, term);
}

} // namespace Waypoint
