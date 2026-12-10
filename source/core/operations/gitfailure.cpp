#include "gitfailure.h"

#include <QRegularExpression>

namespace Waypoint
{

namespace
{
bool containsAny(const QByteArray &text, std::initializer_list<const char *> markers)
{
    for (const char *marker : markers) {
        if (text.contains(marker)) {
            return true;
        }
    }
    return false;
}
} // namespace

GitFailure classifyFailure(const GitResult &result)
{
    if (result.ok) {
        return GitFailure::None;
    }
    const QByteArray output = result.standardError + '\n' + result.standardOutput;

    if (containsAny(output, {"index.lock': File exists", "Another git process seems to be running"})) {
        return GitFailure::IndexLocked;
    }
    if (output.contains("detected dubious ownership")) {
        return GitFailure::DubiousOwnership;
    }
    // GitHub: "GH001: Large files detected" / "this exceeds GitHub's file size limit".
    if (containsAny(output, {"GH001", "exceeds GitHub's file size limit", "exceeds the maximum allowed size", "is larger than the allowed size"})) {
        return GitFailure::LargeFileRefused;
    }
    if (containsAny(output,
                    {"Repository not found",
                     "does not appear to be a git repository",
                     "The requested URL returned error: 404",
                     "could not be found or you don't have permission",
                     "The project you were looking for could not be found"})
        || (output.contains("Permission to ") && output.contains(" denied to "))) {
        return GitFailure::RepositoryNotFound;
    }
    if (containsAny(output,
                    {"Authentication failed",
                     "Permission denied (publickey",
                     "could not read Username",
                     "could not read Password",
                     "terminal prompts disabled",
                     "HTTP Basic: Access denied",
                     "Invalid username or password",
                     "Invalid username or token",
                     "The requested URL returned error: 401",
                     "The requested URL returned error: 403",
                     "Host key verification failed"})) {
        return GitFailure::AuthenticationFailed;
    }
    if (containsAny(output,
                    {"Could not resolve host",
                     "Could not resolve hostname",
                     "Temporary failure in name resolution",
                     "Connection refused",
                     "Connection timed out",
                     "Operation timed out",
                     "Network is unreachable",
                     "No route to host",
                     "Failed to connect to",
                     "Connection reset by peer",
                     "ssh: connect to host"})) {
        return GitFailure::NetworkUnreachable;
    }
    if (containsAny(output, {"nothing to commit", "no changes added to commit", "nothing added to commit"})) {
        return GitFailure::NothingToCommit;
    }
    if (containsAny(output, {"Please tell me who you are", "Author identity unknown", "empty ident name"})) {
        return GitFailure::IdentityUnknown;
    }
    // git mergetool / difftool: "The merge tool kdiff3 is not available as 'kdiff3'".
    if (output.contains("is not available as") || output.contains("Unknown merge tool") || output.contains("Unknown diff tool")) {
        return GitFailure::ToolMissing;
    }
    return GitFailure::Other;
}

QString refusedFilePath(const QByteArray &standardError)
{
    // "remote: error: File big.bin is 120.00 MB; this exceeds GitHub's file size limit of 100.00 MB"
    static const QRegularExpression pattern(QStringLiteral("File (.+) is [0-9.]+ MB; this exceeds"));
    const QRegularExpressionMatch match = pattern.match(QString::fromUtf8(standardError));
    return match.hasMatch() ? match.captured(1) : QString();
}

QString serverMessage(const QByteArray &standardError)
{
    QStringList lines;
    for (const QByteArray &line : standardError.split('\n')) {
        if (line.startsWith("remote:")) {
            lines << QString::fromUtf8(line.mid(7)).trimmed();
        }
    }
    while (!lines.isEmpty() && lines.constLast().isEmpty()) {
        lines.removeLast();
    }
    return lines.join(QLatin1Char('\n'));
}

} // namespace Waypoint
