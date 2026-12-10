#pragma once

#include <QString>

namespace Waypoint
{

/**
 * The address of a server (specs.md, seção 7.2.3), as typed or pasted by the
 * user, for cloning, connecting and changing the server.
 */
struct RemoteAddress {
    enum class Problem {
        None,
        Empty,
        /// Would be read as an option by git.
        LeadingDash,
        ControlCharacters,
        /// Only https://, ssh://, user@host:path and local paths are accepted.
        Unsupported,
        /// https:// with a user or password: it would stay in plain text in .git/config (P3).
        Credentials,
    };
    enum class Kind {
        Https,
        Ssh,
        ScpLike,
        Local,
        Unknown,
    };

    Problem problem = Problem::Empty;
    Kind kind = Kind::Unknown;
    /// The address to use, trimmed.
    QString address;
    /// For Problem::Credentials: the same address without user and password.
    QString withoutCredentials;
    QString host;
    /// "github" or "gitlab" for those services; empty otherwise.
    QString service;
    QString owner;
    /// Repository name, without ".git".
    QString repository;

    static RemoteAddress parse(const QString &text);

    bool isValid() const
    {
        return problem == Problem::None;
    }
    /// git@github.com:owner/repo.git, for GitHub and GitLab; empty otherwise.
    QString sshForm() const;
    /// A folder name for a clone: the repository's name.
    QString suggestedFolderName() const;
};

} // namespace Waypoint
