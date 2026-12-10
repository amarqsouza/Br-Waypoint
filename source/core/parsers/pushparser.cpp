#include "pushparser.h"

#include <algorithm>

namespace Waypoint
{

namespace
{
PushRefStatus::Outcome outcomeFor(char flag)
{
    switch (flag) {
    case ' ':
        return PushRefStatus::Outcome::FastForward;
    case '+':
        return PushRefStatus::Outcome::Forced;
    case '-':
        return PushRefStatus::Outcome::Deleted;
    case '*':
        return PushRefStatus::Outcome::NewRef;
    case '!':
        return PushRefStatus::Outcome::Rejected;
    case '=':
        return PushRefStatus::Outcome::UpToDate;
    default:
        return PushRefStatus::Outcome::Unknown;
    }
}

PushRefStatus::Rejection rejectionFor(const QString &summary, const QString &reason)
{
    if (summary == QLatin1String("[remote rejected]")) {
        return PushRefStatus::Rejection::RemoteRejected;
    }
    if (summary == QLatin1String("[remote failure]")) {
        return PushRefStatus::Rejection::RemoteFailure;
    }
    if (reason == QLatin1String("fetch first")) {
        return PushRefStatus::Rejection::FetchFirst;
    }
    if (reason == QLatin1String("non-fast-forward")) {
        return PushRefStatus::Rejection::NonFastForward;
    }
    if (reason == QLatin1String("stale info")) {
        return PushRefStatus::Rejection::StaleInfo;
    }
    return PushRefStatus::Rejection::Other;
}
} // namespace

bool PushResult::anyRejected() const
{
    return std::any_of(refs.cbegin(), refs.cend(), [](const PushRefStatus &ref) {
        return ref.outcome == PushRefStatus::Outcome::Rejected;
    });
}

bool PushResult::hasRejection(PushRefStatus::Rejection rejection) const
{
    return std::any_of(refs.cbegin(), refs.cend(), [rejection](const PushRefStatus &ref) {
        return ref.rejection == rejection;
    });
}

PushResult parsePushPorcelain(const QByteArray &output)
{
    PushResult result;
    const QList<QByteArray> lines = output.split('\n');
    for (const QByteArray &line : lines) {
        if (line.startsWith("To ")) {
            result.destination = QString::fromUtf8(line.mid(3));
            continue;
        }
        if (line == "Done") {
            result.complete = true;
            continue;
        }
        // <flag> TAB <from>:<to> TAB <summary> [(<reason>)]
        const QList<QByteArray> fields = line.split('\t');
        if (fields.size() < 3 || fields.at(0).size() != 1) {
            continue;
        }

        PushRefStatus ref;
        ref.outcome = outcomeFor(fields.at(0).at(0));
        const QString refs = QString::fromUtf8(fields.at(1));
        const qsizetype colon = refs.indexOf(QLatin1Char(':'));
        ref.source = colon >= 0 ? refs.left(colon) : refs;
        ref.destination = colon >= 0 ? refs.mid(colon + 1) : QString();

        const QString text = QString::fromUtf8(fields.mid(2).join('\t')).trimmed();
        const qsizetype open = text.indexOf(QLatin1Char('('));
        if (open >= 0 && text.endsWith(QLatin1Char(')'))) {
            ref.summary = text.left(open).trimmed();
            ref.reason = text.mid(open + 1, text.size() - open - 2);
        } else {
            ref.summary = text;
        }
        if (ref.outcome == PushRefStatus::Outcome::Rejected) {
            ref.rejection = rejectionFor(ref.summary, ref.reason);
        }
        result.refs.append(ref);
    }
    return result;
}

} // namespace Waypoint
