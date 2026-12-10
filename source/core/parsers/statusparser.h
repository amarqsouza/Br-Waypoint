#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

namespace Waypoint
{

/** Branch headers of `git status --porcelain=v2 --branch`. */
struct BranchInfo {
    /// Commit of HEAD; empty while the repository has no commit yet.
    QString oid;
    /// No commit yet: HEAD is "(initial)".
    bool initial = false;
    /// Branch name; empty when detached.
    QString head;
    bool detached = false;
    /// e.g. "origin/main"; empty when the branch has no upstream.
    QString upstream;
    bool hasAheadBehind = false;
    /// Commits not sent to the upstream yet ("não enviados").
    int ahead = 0;
    /// Commits on the upstream that are not here yet.
    int behind = 0;
};

/** One file in `git status --porcelain=v2 -z`. */
struct StatusEntry {
    enum class Kind {
        Ordinary, ///< "1": changed tracked file
        Renamed, ///< "2" with R
        Copied, ///< "2" with C
        Unmerged, ///< "u": in conflict
        Untracked, ///< "?"
        Ignored, ///< "!"
    };

    Kind kind = Kind::Ordinary;
    /// Status in the index (X) and in the work tree (Y): '.', 'M', 'T', 'A', 'D', 'R', 'C' or 'U'.
    char index = '.';
    char workTree = '.';
    /// Path relative to the repository root, with '/' separators. A directory ends with '/'.
    QString path;
    /// The same path as git wrote it: pass this back to git, never the decoded one.
    QByteArray rawPath;
    /// Previous path of a rename or copy.
    QString originalPath;
    QByteArray rawOriginalPath;
    /// Similarity score of a rename or copy, e.g. 100.
    int score = 0;
    bool submodule = false;
    /// A symbolic link in one of the versions (mode 120000).
    bool symlink = false;
    bool submoduleCommitChanged = false;
    bool submoduleModified = false;
    bool submoduleUntracked = false;

    bool isConflicted() const;
    bool isUntracked() const;
    bool isIgnored() const;
    /// Has a change prepared in the index (staging area).
    bool isStaged() const;
    /// Has a change in the work tree that is not in the index.
    bool hasWorkTreeChange() const;
    /// Added to the index (new file) or untracked.
    bool isNew() const;
    bool isDeleted() const;
};

struct RepositoryStatus {
    bool valid = false;
    BranchInfo branch;
    QList<StatusEntry> entries;
};

/**
 * Parses the output of `git status --porcelain=v2 --branch -z`. Paths may
 * hold spaces, Unicode, line breaks and a leading '-' (specs.md, P5).
 * Unknown lines are ignored, so newer git versions keep working.
 */
RepositoryStatus parseStatusPorcelainV2(const QByteArray &output);

} // namespace Waypoint
