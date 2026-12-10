#include "filechecks.h"

namespace Waypoint::FileChecks
{

bool looksLikeSecret(const QString &path)
{
    const QString name = path.section(QLatin1Char('/'), -1).toLower();
    return name == QLatin1String(".env") || name.startsWith(QLatin1String(".env.")) || name == QLatin1String("id_rsa") || name == QLatin1String("id_ed25519")
        || name == QLatin1String("id_ecdsa") || name == QLatin1String("id_dsa") || name.endsWith(QLatin1String(".pem")) || name.endsWith(QLatin1String(".key"))
        || name.startsWith(QLatin1String("credentials"));
}

} // namespace Waypoint::FileChecks
