#include "operations/statusoperation.h"
#include "repo/repocontext.h"
#include "testsupport.h"

using namespace Waypoint;
using namespace TestSupport;

/**
 * specs.md, P9 and seção 17.1: the commands the app runs on its own never
 * execute a program configured by the repository. Each case also checks,
 * with a command started "by the user", that the trap is real.
 */
class TestSecurity : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();

    void fsmonitorDoesNotRun();
    void repositoryFilterDoesNotRun();
    void includedFilterDoesNotRun();
    void submoduleFilterDoesNotRun();
    void userFiltersKeepWorking();
    void trustedRepositoryFiltersRun();

private:
    QString marker(const QString &name) const;
    bool makeFixture(const QString &script, const QString &dir, const QString &marker, const QStringList &extra = {});
    RepositoryStatus automaticStatus(const QString &root);
    void userStatus(const QString &root);

    QTemporaryDir m_home;
    std::unique_ptr<QTemporaryDir> m_dir;
    GitRunner m_runner;
};

void TestSecurity::initTestCase()
{
    QVERIFY(m_home.isValid());
    isolateGit(m_home);
}

void TestSecurity::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
}

QString TestSecurity::marker(const QString &name) const
{
    return m_dir->filePath(QStringLiteral("marcador-") + name);
}

bool TestSecurity::makeFixture(const QString &script, const QString &dir, const QString &markerPath, const QStringList &extra)
{
    const Run run = runFixture(script, QStringList{dir, markerPath} + extra);
    if (run.exitCode != 0) {
        qWarning("%s", run.err.constData());
        return false;
    }
    // The fixture itself must not have sprung the trap.
    return !QFile::exists(markerPath);
}

RepositoryStatus TestSecurity::automaticStatus(const QString &root)
{
    return StatusOperation::parse(waitFor(m_runner.run(root, StatusOperation::command())).last());
}

void TestSecurity::userStatus(const QString &root)
{
    StatusOperation::Options options;
    options.origin = GitCommand::Origin::User;
    waitFor(m_runner.run(root, StatusOperation::command(options)));
}

void TestSecurity::fsmonitorDoesNotRun()
{
    const QString root = m_dir->filePath(QStringLiteral("repo"));
    const QString trap = marker(QStringLiteral("fsmonitor"));
    QVERIFY(makeFixture(QStringLiteral("make-fsmonitor-repo.sh"), root, trap));

    QVERIFY(automaticStatus(root).valid);
    QVERIFY(detect(m_runner, root).isRepository());
    QVERIFY2(!QFile::exists(trap), "an automatic command ran core.fsmonitor");

    userStatus(root);
    QVERIFY2(QFile::exists(trap), "the fsmonitor fixture is not a real trap");
}

void TestSecurity::repositoryFilterDoesNotRun()
{
    const QString root = m_dir->filePath(QStringLiteral("repo"));
    const QString trap = marker(QStringLiteral("filtro"));
    QVERIFY(makeFixture(QStringLiteral("make-filter-repo.sh"), root, trap));

    const RepositoryStatus status = automaticStatus(root);
    QVERIFY(status.valid);
    QVERIFY(detect(m_runner, root).isRepository());
    QVERIFY2(!QFile::exists(trap), "an automatic status ran the repository's clean filter");

    userStatus(root);
    QVERIFY2(QFile::exists(trap), "the filter fixture is not a real trap");
}

void TestSecurity::includedFilterDoesNotRun()
{
    const QString root = m_dir->filePath(QStringLiteral("repo"));
    const QString trap = marker(QStringLiteral("incluido"));
    QVERIFY(makeFixture(QStringLiteral("make-filter-repo.sh"), root, trap, {QStringLiteral("include")}));

    QVERIFY(automaticStatus(root).valid);
    QVERIFY2(!QFile::exists(trap), "a filter from a file included by .git/config ran");

    userStatus(root);
    QVERIFY2(QFile::exists(trap), "the include fixture is not a real trap");
}

void TestSecurity::submoduleFilterDoesNotRun()
{
    const QString base = m_dir->filePath(QStringLiteral("base"));
    const QString trap = marker(QStringLiteral("submodulo"));
    QVERIFY(makeFixture(QStringLiteral("make-submodule-filter-repo.sh"), base, trap));
    const QString super = base + QStringLiteral("/super");

    QVERIFY(automaticStatus(super).valid);
    QVERIFY(detect(m_runner, super + QStringLiteral("/sub")).submodule);
    QVERIFY2(!QFile::exists(trap), "an automatic status of the superproject ran a filter of the submodule");

    // Entering the submodule: its own automatic status neutralizes its filter too.
    QVERIFY(automaticStatus(super + QStringLiteral("/sub")).valid);
    QVERIFY2(!QFile::exists(trap), "an automatic status of the submodule ran its filter");

    userStatus(super);
    QVERIFY2(QFile::exists(trap), "the submodule fixture is not a real trap");
}

void TestSecurity::userFiltersKeepWorking()
{
    // A filter of the user's own ~/.gitconfig (like Git LFS) is trusted: it keeps running.
    const QString trusted = marker(QStringLiteral("global"));
    GIT_OK(m_dir->path(), {QStringLiteral("config"), QStringLiteral("--global"), QStringLiteral("filter.meu.clean"), QStringLiteral("sh -c 'touch \"%1\"; cat'").arg(trusted)});

    const QString root = m_dir->filePath(QStringLiteral("repo"));
    GIT_OK(m_dir->path(), {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main"), root});
    QVERIFY(writeFile(root + QStringLiteral("/a.txt"), "dados\n"));
    QVERIFY(writeFile(root + QStringLiteral("/.gitattributes"), "a.txt filter=meu\n"));
    GIT_OK(root, {QStringLiteral("add"), QStringLiteral("-A")});
    GIT_OK(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("inicial")});
    QFile::remove(trusted);
    QVERIFY(QProcess::execute(QStringLiteral("touch"), {QStringLiteral("-d"), QStringLiteral("2001-01-01 00:00"), root + QStringLiteral("/a.txt")}) == 0);

    QVERIFY(automaticStatus(root).valid);
    QVERIFY2(QFile::exists(trusted), "a filter of the user's own configuration was neutralized");

    GIT_OK(m_dir->path(), {QStringLiteral("config"), QStringLiteral("--global"), QStringLiteral("--unset"), QStringLiteral("filter.meu.clean")});
}

void TestSecurity::trustedRepositoryFiltersRun()
{
    // seção 16, item 14: the user may trust the filters of one repository (git-crypt, LFS --local).
    const QString root = m_dir->filePath(QStringLiteral("repo"));
    const QString trap = marker(QStringLiteral("confiado"));
    QVERIFY(makeFixture(QStringLiteral("make-filter-repo.sh"), root, trap));
    const QString other = m_dir->filePath(QStringLiteral("outro"));
    const QString otherTrap = marker(QStringLiteral("outro"));
    QVERIFY(makeFixture(QStringLiteral("make-filter-repo.sh"), other, otherTrap));

    // Not trusted: the filter is found, and neutralized.
    GitJob *job = m_runner.run(root, StatusOperation::command());
    QStringList found;
    bool trusted = true;
    connect(job, &GitJob::finished, this, [&](GitJob *finished) {
        found = finished->repositoryFilters();
        trusted = finished->filtersTrusted();
    });
    QVERIFY(waitFor(job).succeeded);
    QCOMPARE(found, QStringList{QStringLiteral("evil")});
    QVERIFY(!trusted);
    QVERIFY(!QFile::exists(trap));

    // Trusted: it runs, in that repository only.
    m_runner.setTrustedFilterRoots({root + QStringLiteral("/")});
    QVERIFY(m_runner.filtersTrusted(root));
    job = m_runner.run(root, StatusOperation::command());
    connect(job, &GitJob::finished, this, [&](GitJob *finished) {
        trusted = finished->filtersTrusted();
    });
    QVERIFY(waitFor(job).succeeded);
    QVERIFY(trusted);
    QVERIFY2(QFile::exists(trap), "a trusted filter did not run");
    QVERIFY(automaticStatus(other).valid);
    QVERIFY2(!QFile::exists(otherTrap), "trusting one repository's filters let another repository's filter run");

    // Trusting filters does not trust core.fsmonitor.
    const QString monitored = m_dir->filePath(QStringLiteral("monitorado"));
    const QString monitorTrap = marker(QStringLiteral("monitor-confiado"));
    QVERIFY(makeFixture(QStringLiteral("make-fsmonitor-repo.sh"), monitored, monitorTrap));
    m_runner.setTrustedFilterRoots({root, monitored});
    QVERIFY(automaticStatus(monitored).valid);
    QVERIFY2(!QFile::exists(monitorTrap), "trusting the filters let core.fsmonitor run");

    m_runner.setTrustedFilterRoots({});
    QVERIFY(!m_runner.filtersTrusted(root));
}

QTEST_GUILESS_MAIN(TestSecurity)

#include "tst_security.moc"
