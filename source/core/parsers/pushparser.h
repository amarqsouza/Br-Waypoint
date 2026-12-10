#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

namespace Waypoint
{

/** Result of one ref in `git push --porcelain`. */
struct PushRefStatus {
    enum class Outcome {
        FastForward, ///< ' '
        Forced, ///< '+'
        Deleted, ///< '-'
        NewRef, ///< '*'
        Rejected, ///< '!'
        UpToDate, ///< '='
        Unknown,
    };
    enum class Rejection {
        None,
        /// The server has commits this computer never saw (another clone pushed first).
        FetchFirst,
        /// The server has commits that were fetched but not merged.
        NonFastForward,
        StaleInfo,
        /// Refused by the server: protected branch, hook... (specs.md, seção 9).
        RemoteRejected,
        RemoteFailure,
        Other,
    };

    Outcome outcome = Outcome::Unknown;
    Rejection rejection = Rejection::None;
    QString source; ///< e.g. refs/heads/main
    QString destination; ///< e.g. refs/heads/main
    QString summary; ///< e.g. "[rejected]", "abc..def", "[new branch]"
    QString reason; ///< text in parentheses; for RemoteRejected, the server's message
};

struct PushResult {
    /// The URL after "To"; may hold credentials, so mask it before showing.
    QString destination;
    QList<PushRefStatus> refs;
    /// The "Done" line was reached.
    bool complete = false;

    bool anyRejected() const;
    bool hasRejection(PushRefStatus::Rejection rejection) const;
};

/** Parses the standard output of `git push --porcelain` (specs.md, seção 5.2). */
PushResult parsePushPorcelain(const QByteArray &output);

} // namespace Waypoint
