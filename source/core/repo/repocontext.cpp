#include "repocontext.h"

#include "runner/gitrunner.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

namespace Waypoint
{

namespace
{
constexpr qint64 gitFileMaxSize = 4096;

/// Git ends a path with one newline; the path itself may contain newlines.
QString pathFromOutput(const QByteArray &output)
{
    QByteArray bytes = output;
    if (bytes.endsWith('\n')) {
        bytes.chop(1);
    }
    return QFile::decodeName(bytes);
}

QString stderrText(const GitResult &result)
{
    return QString::fromUtf8(result.standardError).trimmed();
}
} // namespace

RepoContext parseRepoProbe(const QString &folder, const GitResult &result)
{
    RepoContext context;
    context.folder = folder;
    context.errorDetail = stderrText(result);

    if (!result.started) {
        context.kind = RepoContext::Kind::GitMissing;
        return context;
    }

    // --is-bare-repository, --is-inside-git-dir and --is-inside-work-tree print
    // one line each; --show-toplevel comes last, so its path is the rest of
    // the output, and it fails (after the three lines) outside a work tree.
    const QByteArray &output = result.standardOutput;
    QList<QByteArray> flags;
    qsizetype position = 0;
    while (flags.size() < 3) {
        const qsizetype newline = output.indexOf('\n', position);
        if (newline < 0) {
            break;
        }
        flags.append(output.mid(position, newline - position));
        position = newline + 1;
    }

    if (flags.size() < 3) {
        if (context.errorDetail.contains(QLatin1String("detected dubious ownership"))) {
            context.kind = RepoContext::Kind::DubiousOwnership;
            static const QRegularExpression pathPattern(QStringLiteral("dubious ownership in repository at '(.*)'"));
            const QRegularExpressionMatch match = pathPattern.match(context.errorDetail);
            context.dubiousPath = match.hasMatch() ? match.captured(1) : folder;
        } else if (context.errorDetail.contains(QLatin1String("not a git repository"))) {
            context.kind = RepoContext::Kind::Outside;
        } else {
            context.kind = RepoContext::Kind::Error;
        }
        return context;
    }

    if (flags.at(0) == "true") {
        context.kind = RepoContext::Kind::Bare;
    } else if (flags.at(1) == "true") {
        context.kind = RepoContext::Kind::InsideGitDir;
    } else if (flags.at(2) == "true") {
        context.root = pathFromOutput(output.mid(position));
        context.kind = context.root.isEmpty() ? RepoContext::Kind::Error : RepoContext::Kind::WorkTree;
        if (context.kind == RepoContext::Kind::WorkTree) {
            context.errorDetail.clear();
        }
    } else {
        context.kind = RepoContext::Kind::Outside;
    }
    return context;
}

RepoContextJob *RepoContextJob::detect(GitRunner *runner, const QString &folder, QObject *parent)
{
    auto *job = new RepoContextJob(runner, folder, parent ? parent : runner);
    job->start();
    return job;
}

RepoContextJob::RepoContextJob(GitRunner *runner, const QString &folder, QObject *parent)
    : QObject(parent)
    , m_runner(runner)
{
    m_context.folder = folder;
}

RepoContext RepoContextJob::context() const
{
    return m_context;
}

void RepoContextJob::start()
{
    const GitCommand probe = GitCommand::automatic({
                                                       QStringLiteral("rev-parse"),
                                                       QStringLiteral("--is-bare-repository"),
                                                       QStringLiteral("--is-inside-git-dir"),
                                                       QStringLiteral("--is-inside-work-tree"),
                                                       QStringLiteral("--show-toplevel"),
                                                   })
                                 .accepting({0, 128});
    GitJob *job = m_runner->run(m_context.folder, probe);
    connect(job, &GitJob::finished, this, &RepoContextJob::probeFinished);
}

void RepoContextJob::probeFinished(GitJob *job)
{
    m_context = parseRepoProbe(m_context.folder, job->lastResult());
    if (m_context.kind != RepoContext::Kind::WorkTree || !m_runner) {
        finish();
        return;
    }

    readGitFile();

    const GitCommand superproject = GitCommand::automatic({QStringLiteral("rev-parse"), QStringLiteral("--show-superproject-working-tree")});
    GitJob *next = m_runner->run(m_context.root, superproject);
    connect(next, &GitJob::finished, this, &RepoContextJob::superprojectFinished);
}

void RepoContextJob::readGitFile()
{
    const QFileInfo dotGit(m_context.root + QStringLiteral("/.git"));
    if (dotGit.isDir()) {
        m_context.gitDir = dotGit.absoluteFilePath();
        return;
    }
    if (!dotGit.isFile()) {
        return;
    }
    // A worktree or an absorbed submodule: "gitdir: <path>".
    QFile file(dotGit.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }
    const QByteArray content = file.read(gitFileMaxSize);
    if (!content.startsWith("gitdir: ")) {
        return;
    }
    const QString path = QFile::decodeName(content.mid(8).trimmed());
    m_context.gitDir = QDir::cleanPath(QDir(m_context.root).absoluteFilePath(path));
    // Only the git directory of a linked worktree has a "commondir" file.
    m_context.linkedWorktree = QFileInfo::exists(m_context.gitDir + QStringLiteral("/commondir"));
}

void RepoContextJob::superprojectFinished(GitJob *job)
{
    const GitResult result = job->lastResult();
    const QString superproject = result.ok ? pathFromOutput(result.standardOutput) : QString();
    if (!superproject.isEmpty()) {
        m_context.submodule = true;
        m_context.nested = true;
        m_context.superproject = superproject;
        checkIgnored();
        return;
    }

    // Not a submodule: is there a repository around this one anyway?
    const QString parent = QFileInfo(m_context.root).absolutePath();
    if (!m_runner || parent == m_context.root) {
        checkIgnored();
        return;
    }
    const GitCommand outer = GitCommand::automatic({QStringLiteral("rev-parse"), QStringLiteral("--show-toplevel")}).accepting({0, 128});
    GitJob *next = m_runner->run(parent, outer);
    connect(next, &GitJob::finished, this, &RepoContextJob::parentFinished);
}

void RepoContextJob::parentFinished(GitJob *job)
{
    const GitResult result = job->lastResult();
    if (result.ok && result.exitCode == 0) {
        const QString outer = pathFromOutput(result.standardOutput);
        if (!outer.isEmpty()) {
            m_context.nested = true;
            m_context.superproject = outer;
        }
    }
    checkIgnored();
}

void RepoContextJob::checkIgnored()
{
    // git reports the root with symbolic links resolved; compare like with like.
    const QString canonicalFolder = QFileInfo(m_context.folder).canonicalFilePath();
    const QString relative = QDir(m_context.root).relativeFilePath(canonicalFolder.isEmpty() ? m_context.folder : canonicalFolder);
    if (!m_runner || relative.isEmpty() || relative == QLatin1String(".") || relative == QLatin1String("..")
        || relative.startsWith(QLatin1String("../"))) {
        finish();
        return;
    }
    const GitCommand checkIgnore = GitCommand::automatic({QStringLiteral("check-ignore"), QStringLiteral("-q"), QStringLiteral("--"), relative}).accepting({0, 1});
    GitJob *job = m_runner->run(m_context.root, checkIgnore);
    connect(job, &GitJob::finished, this, &RepoContextJob::ignoredFinished);
}

void RepoContextJob::ignoredFinished(GitJob *job)
{
    const GitResult result = job->lastResult();
    m_context.folderIgnored = result.ok && result.exitCode == 0;
    finish();
}

void RepoContextJob::finish()
{
    Q_EMIT finished(m_context);
    deleteLater();
}

} // namespace Waypoint
