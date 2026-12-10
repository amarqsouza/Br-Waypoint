#include "filtertrust.h"

#include "runner/gitrunner.h"

#include <KConfigGroup>
#include <KSharedConfig>

#include <QDir>
#include <QFileInfo>
#include <QPointer>

namespace Waypoint
{

namespace
{
KConfigGroup settings()
{
    return KSharedConfig::openConfig()->group(QStringLiteral("TrustedFilters"));
}
} // namespace

FilterTrust::FilterTrust(QObject *parent)
    : QObject(parent)
    , m_folders(settings().readEntry("Folders", QStringList()))
{
}

FilterTrust *FilterTrust::instance()
{
    static FilterTrust trust;
    return &trust;
}

QString FilterTrust::key(const QString &repositoryRoot)
{
    const QString canonical = QFileInfo(repositoryRoot).canonicalFilePath();
    return canonical.isEmpty() ? QDir::cleanPath(repositoryRoot) : canonical;
}

QStringList FilterTrust::folders() const
{
    return m_folders;
}

bool FilterTrust::isTrusted(const QString &repositoryRoot) const
{
    return !repositoryRoot.isEmpty() && m_folders.contains(key(repositoryRoot));
}

void FilterTrust::setTrusted(const QString &repositoryRoot, bool trusted)
{
    if (repositoryRoot.isEmpty() || isTrusted(repositoryRoot) == trusted) {
        return;
    }
    if (trusted) {
        m_folders << key(repositoryRoot);
    } else {
        m_folders.removeAll(key(repositoryRoot));
    }
    KConfigGroup group = settings();
    group.writeEntry("Folders", m_folders);
    group.sync();
    Q_EMIT changed();
}

void FilterTrust::follow(GitRunner *runner)
{
    if (!runner) {
        return;
    }
    runner->setTrustedFilterRoots(m_folders);
    const QPointer<GitRunner> target(runner);
    connect(this, &FilterTrust::changed, runner, [this, target] {
        if (target) {
            target->setTrustedFilterRoots(m_folders);
        }
    });
}

} // namespace Waypoint
