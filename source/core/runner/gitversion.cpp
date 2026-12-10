#include "gitversion.h"

#include <QString>

namespace Waypoint
{

QVersionNumber parseGitVersion(const QByteArray &output)
{
    // Only the first line matters; the rest, if any, is ignored.
    const QString firstLine = QString::fromUtf8(output).section(QLatin1Char('\n'), 0, 0).trimmed();
    const QLatin1StringView prefix("git version ");
    if (!firstLine.startsWith(prefix)) {
        return {};
    }

    // Accepts suffixes such as "2.39.2 (Apple Git-143)" or "2.47.3.windows.1".
    qsizetype suffixIndex = 0;
    const QVersionNumber version = QVersionNumber::fromString(QStringView(firstLine).mid(prefix.size()), &suffixIndex);
    if (version.segmentCount() < 2) {
        return {};
    }
    return version;
}

QStringList gitVersionArguments()
{
    return {QStringLiteral("--version")};
}

bool isSupportedGitVersion(const QVersionNumber &version)
{
    // normalized() drops trailing zeros, so "2.28" and "2.28.0" compare equal.
    return !version.isNull() && version.normalized() >= minimumGitVersion.normalized();
}

} // namespace Waypoint
