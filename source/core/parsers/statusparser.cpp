#include "statusparser.h"

#include <QFile>

namespace Waypoint
{

namespace
{
/**
 * Splits @p record into @p count fields separated by single spaces; the last
 * field is the rest of the record, so it may contain spaces (the path).
 * Returns an empty list when there are fewer fields.
 */
QList<QByteArray> splitFields(const QByteArray &record, int count)
{
    QList<QByteArray> fields;
    qsizetype start = 0;
    for (int i = 0; i < count - 1; ++i) {
        const qsizetype space = record.indexOf(' ', start);
        if (space < 0) {
            return {};
        }
        fields.append(record.mid(start, space - start));
        start = space + 1;
    }
    fields.append(record.mid(start));
    return fields;
}

QString decodePath(const QByteArray &raw)
{
    return QFile::decodeName(raw);
}

void parseHeader(const QByteArray &record, BranchInfo &branch)
{
    // "# <key> <value>"
    const QList<QByteArray> fields = splitFields(record, 3);
    if (fields.size() != 3) {
        return;
    }
    const QByteArray &key = fields.at(1);
    const QByteArray &value = fields.at(2);
    if (key == "branch.oid") {
        branch.initial = value == "(initial)";
        branch.oid = branch.initial ? QString() : QString::fromLatin1(value);
    } else if (key == "branch.head") {
        branch.detached = value == "(detached)";
        branch.head = branch.detached ? QString() : QString::fromUtf8(value);
    } else if (key == "branch.upstream") {
        branch.upstream = QString::fromUtf8(value);
    } else if (key == "branch.ab") {
        // "+<ahead> -<behind>"
        const QList<QByteArray> counts = value.split(' ');
        if (counts.size() == 2 && counts.at(0).startsWith('+') && counts.at(1).startsWith('-')) {
            bool aheadOk = false;
            bool behindOk = false;
            const int ahead = counts.at(0).mid(1).toInt(&aheadOk);
            const int behind = counts.at(1).mid(1).toInt(&behindOk);
            if (aheadOk && behindOk) {
                branch.hasAheadBehind = true;
                branch.ahead = ahead;
                branch.behind = behind;
            }
        }
    }
}

void applyModes(StatusEntry &entry, const QList<QByteArray> &modes)
{
    for (const QByteArray &mode : modes) {
        if (mode == "120000") {
            entry.symlink = true;
        }
    }
}

void applyXYAndSubmodule(StatusEntry &entry, const QByteArray &xy, const QByteArray &sub)
{
    if (xy.size() == 2) {
        entry.index = xy.at(0);
        entry.workTree = xy.at(1);
    }
    // "N..." for a regular file, "S<c><m><u>" for a submodule.
    if (sub.size() == 4 && sub.at(0) == 'S') {
        entry.submodule = true;
        entry.submoduleCommitChanged = sub.at(1) == 'C';
        entry.submoduleModified = sub.at(2) == 'M';
        entry.submoduleUntracked = sub.at(3) == 'U';
    }
}
} // namespace

bool StatusEntry::isConflicted() const
{
    return kind == Kind::Unmerged;
}

bool StatusEntry::isUntracked() const
{
    return kind == Kind::Untracked;
}

bool StatusEntry::isIgnored() const
{
    return kind == Kind::Ignored;
}

bool StatusEntry::isStaged() const
{
    return (kind == Kind::Ordinary || kind == Kind::Renamed || kind == Kind::Copied) && index != '.';
}

bool StatusEntry::hasWorkTreeChange() const
{
    return (kind == Kind::Ordinary || kind == Kind::Renamed || kind == Kind::Copied) && workTree != '.';
}

bool StatusEntry::isNew() const
{
    return kind == Kind::Untracked || (kind == Kind::Ordinary && index == 'A');
}

bool StatusEntry::isDeleted() const
{
    return (kind == Kind::Ordinary || kind == Kind::Renamed || kind == Kind::Copied) && (index == 'D' || workTree == 'D');
}

RepositoryStatus parseStatusPorcelainV2(const QByteArray &output)
{
    RepositoryStatus status;
    status.valid = true;

    const QList<QByteArray> records = output.split('\0');
    for (qsizetype i = 0; i < records.size(); ++i) {
        const QByteArray &record = records.at(i);
        if (record.isEmpty()) {
            continue;
        }

        switch (record.at(0)) {
        case '#':
            parseHeader(record, status.branch);
            break;

        case '1': {
            // 1 <XY> <sub> <mH> <mI> <mW> <hH> <hI> <path>
            const QList<QByteArray> fields = splitFields(record, 9);
            if (fields.size() != 9) {
                break;
            }
            StatusEntry entry;
            entry.kind = StatusEntry::Kind::Ordinary;
            applyXYAndSubmodule(entry, fields.at(1), fields.at(2));
            applyModes(entry, fields.mid(3, 3));
            entry.rawPath = fields.at(8);
            entry.path = decodePath(entry.rawPath);
            status.entries.append(entry);
            break;
        }

        case '2': {
            // 2 <XY> <sub> <mH> <mI> <mW> <hH> <hI> <X><score> <path> NUL <origPath>
            const QList<QByteArray> fields = splitFields(record, 10);
            if (fields.size() != 10) {
                break;
            }
            StatusEntry entry;
            const QByteArray &scoreField = fields.at(8);
            entry.kind = scoreField.startsWith('C') ? StatusEntry::Kind::Copied : StatusEntry::Kind::Renamed;
            entry.score = scoreField.mid(1).toInt();
            applyXYAndSubmodule(entry, fields.at(1), fields.at(2));
            entry.rawPath = fields.at(9);
            entry.path = decodePath(entry.rawPath);
            if (i + 1 < records.size()) {
                ++i;
                entry.rawOriginalPath = records.at(i);
                entry.originalPath = decodePath(entry.rawOriginalPath);
            }
            status.entries.append(entry);
            break;
        }

        case 'u': {
            // u <XY> <sub> <m1> <m2> <m3> <mW> <h1> <h2> <h3> <path>
            const QList<QByteArray> fields = splitFields(record, 11);
            if (fields.size() != 11) {
                break;
            }
            StatusEntry entry;
            entry.kind = StatusEntry::Kind::Unmerged;
            applyXYAndSubmodule(entry, fields.at(1), fields.at(2));
            applyModes(entry, fields.mid(3, 4));
            entry.rawPath = fields.at(10);
            entry.path = decodePath(entry.rawPath);
            status.entries.append(entry);
            break;
        }

        case '?':
        case '!': {
            if (record.size() < 3 || record.at(1) != ' ') {
                break;
            }
            StatusEntry entry;
            entry.kind = record.at(0) == '?' ? StatusEntry::Kind::Untracked : StatusEntry::Kind::Ignored;
            entry.rawPath = record.mid(2);
            entry.path = decodePath(entry.rawPath);
            status.entries.append(entry);
            break;
        }

        default:
            break; // unknown record: ignored
        }
    }
    return status;
}

} // namespace Waypoint
