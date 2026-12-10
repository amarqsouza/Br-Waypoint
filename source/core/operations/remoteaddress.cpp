#include "remoteaddress.h"

#include <QFileInfo>
#include <QRegularExpression>
#include <QUrl>

namespace Waypoint
{

namespace
{
bool hasControlCharacters(const QString &text)
{
    for (const QChar c : text) {
        if (c.unicode() < 0x20 || c.unicode() == 0x7f) {
            return true;
        }
    }
    return false;
}

QString withoutGitSuffix(QString name)
{
    while (name.endsWith(QLatin1Char('/'))) {
        name.chop(1);
    }
    if (name.endsWith(QLatin1String(".git"))) {
        name.chop(4);
    }
    return name;
}

/// Owner and repository of a GitHub or GitLab path such as "/owner/repo.git".
void readServicePath(RemoteAddress &address, const QString &path)
{
    const QString host = address.host.toLower();
    if (host == QLatin1String("github.com") || host == QLatin1String("www.github.com")) {
        address.service = QStringLiteral("github");
    } else if (host == QLatin1String("gitlab.com")) {
        address.service = QStringLiteral("gitlab");
    }
    QString clean = path;
    while (clean.startsWith(QLatin1Char('/'))) {
        clean.remove(0, 1);
    }
    clean = withoutGitSuffix(clean);
    const qsizetype slash = clean.lastIndexOf(QLatin1Char('/'));
    address.repository = slash >= 0 ? clean.mid(slash + 1) : clean;
    address.owner = slash >= 0 ? clean.left(slash) : QString();
}
} // namespace

RemoteAddress RemoteAddress::parse(const QString &text)
{
    RemoteAddress address;
    address.address = text.trimmed();
    const QString &value = address.address;
    if (value.isEmpty()) {
        address.problem = Problem::Empty;
        return address;
    }
    if (value.startsWith(QLatin1Char('-'))) {
        address.problem = Problem::LeadingDash;
        return address;
    }
    if (hasControlCharacters(value)) {
        address.problem = Problem::ControlCharacters;
        return address;
    }

    if (value.startsWith(QLatin1String("https://"), Qt::CaseInsensitive)) {
        const QUrl url(value, QUrl::StrictMode);
        if (!url.isValid() || url.host().isEmpty()) {
            address.problem = Problem::Unsupported;
            return address;
        }
        address.kind = Kind::Https;
        address.host = url.host();
        readServicePath(address, url.path());
        if (!url.userName().isEmpty() || !url.password().isEmpty()) {
            QUrl clean = url;
            clean.setUserInfo(QString());
            address.withoutCredentials = clean.toString();
            address.problem = Problem::Credentials;
            return address;
        }
        address.problem = Problem::None;
        return address;
    }

    if (value.startsWith(QLatin1String("ssh://"), Qt::CaseInsensitive)) {
        const QUrl url(value, QUrl::StrictMode);
        if (!url.isValid() || url.host().isEmpty() || url.host().startsWith(QLatin1Char('-'))) {
            address.problem = Problem::Unsupported;
            return address;
        }
        address.kind = Kind::Ssh;
        address.host = url.host();
        readServicePath(address, url.path());
        address.problem = Problem::None;
        return address;
    }

    // user@host:path (scp-like), the form GitHub and GitLab show for SSH.
    static const QRegularExpression scpLike(QStringLiteral("^([^@/:\\s]+)@([^@/:\\s]+):(.+)$"));
    const QRegularExpressionMatch match = scpLike.match(value);
    if (match.hasMatch() && !match.captured(2).startsWith(QLatin1Char('-'))) {
        address.kind = Kind::ScpLike;
        address.host = match.captured(2);
        readServicePath(address, match.captured(3));
        address.problem = Problem::None;
        return address;
    }

    // A local path, absolute or from the home folder.
    if (value.startsWith(QLatin1Char('/')) || value.startsWith(QLatin1String("~/")) || value.startsWith(QLatin1String("file://"))) {
        address.kind = Kind::Local;
        QString path = value.startsWith(QLatin1String("file://")) ? QUrl(value).toLocalFile() : value;
        address.repository = withoutGitSuffix(QFileInfo(withoutGitSuffix(path)).fileName());
        address.problem = Problem::None;
        return address;
    }

    address.problem = Problem::Unsupported;
    return address;
}

QString RemoteAddress::sshForm() const
{
    if (service.isEmpty() || owner.isEmpty() || repository.isEmpty()) {
        return {};
    }
    const QString sshHost = service == QLatin1String("github") ? QStringLiteral("github.com") : QStringLiteral("gitlab.com");
    return QStringLiteral("git@%1:%2/%3.git").arg(sshHost, owner, repository);
}

QString RemoteAddress::suggestedFolderName() const
{
    return repository;
}

} // namespace Waypoint
