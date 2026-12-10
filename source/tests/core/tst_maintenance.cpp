#include "operations/commitoperation.h"
#include "operations/conflicts.h"
#include "operations/discard.h"
#include "operations/externaltools.h"
#include "operations/gitignore.h"
#include "operations/history.h"
#include "operations/statusoperation.h"
#include "testsupport.h"

using namespace Waypoint;
using namespace TestSupport;

namespace
{
QByteArray read(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("<missing>");
}

QStringList porcelain(const QString &root)
{
    QStringList lines;
    for (const QByteArray &line : git(root, {QStringLiteral("status"), QStringLiteral("--porcelain"), QStringLiteral("-uall")}).out.split('\n')) {
        if (!line.isEmpty()) {
            lines << QString::fromUtf8(line);
        }
    }
    lines.sort();
    return lines;
}
} // namespace

/** Conflicts, history, comparing, restoring, discarding and ignoring (specs.md, seções 7.4 a 7.8). */
class TestMaintenance : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();

    void conflictKinds();
    void mergeToolResolvesAndLeavesNoBackup();
    void keepRemoveFinishAndAbort();
    void toolsRespectTheUsersChoice();
    void compareRunsTheDiffTool();
    void historyInPages();
    void historyOfARenamedFile();
    void restoreAnOldVersion();
    void discardSendsToTrashFirst();
    void discardWithoutCommits();
    void gitignorePatterns();
    void ignoreATrackedFile();
    void ignoreAfterUndoingTheFirstCommit();

private:
    QString makeRepository(const QString &name);
    void commitFile(const QString &root, const QString &file, const QByteArray &content);
    void makeConflicts(const QString &root);
    RepositoryStatus status(const QString &root);

    QTemporaryDir m_home;
    std::unique_ptr<QTemporaryDir> m_dir;
    GitRunner m_runner;
};

void TestMaintenance::initTestCase()
{
    QVERIFY(m_home.isValid());
    isolateGit(m_home);
}

void TestMaintenance::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
}

QString TestMaintenance::makeRepository(const QString &name)
{
    const QString root = m_dir->filePath(name);
    QDir().mkpath(root);
    git(root, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
    return root;
}

void TestMaintenance::commitFile(const QString &root, const QString &file, const QByteArray &content)
{
    writeFile(root + QLatin1Char('/') + file, content);
    git(root, {QStringLiteral("add"), QStringLiteral("-A")});
    git(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("muda ") + file});
}

RepositoryStatus TestMaintenance::status(const QString &root)
{
    return StatusOperation::parse(waitFor(m_runner.run(root, StatusOperation::command())).last());
}

void TestMaintenance::makeConflicts(const QString &root)
{
    // Both changed, both added, changed here and removed there, removed here and changed there.
    commitFile(root, QStringLiteral("ambos.txt"), "base\n");
    commitFile(root, QStringLiteral("apagado-la.txt"), "base\n");
    commitFile(root, QStringLiteral("apagado-aqui.txt"), "base\n");
    GIT_OK(root, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("servidor")});
    writeFile(root + QStringLiteral("/ambos.txt"), "do servidor\n");
    writeFile(root + QStringLiteral("/novo.txt"), "do servidor\n");
    QFile::remove(root + QStringLiteral("/apagado-la.txt"));
    writeFile(root + QStringLiteral("/apagado-aqui.txt"), "mudado no servidor\n");
    GIT_OK(root, {QStringLiteral("add"), QStringLiteral("-A")});
    GIT_OK(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("servidor")});
    GIT_OK(root, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("main")});
    writeFile(root + QStringLiteral("/ambos.txt"), "daqui\n");
    writeFile(root + QStringLiteral("/novo.txt"), "daqui\n");
    writeFile(root + QStringLiteral("/apagado-la.txt"), "mudado aqui\n");
    QFile::remove(root + QStringLiteral("/apagado-aqui.txt"));
    GIT_OK(root, {QStringLiteral("add"), QStringLiteral("-A")});
    GIT_OK(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("aqui")});
    QCOMPARE(git(root, {QStringLiteral("merge"), QStringLiteral("--no-edit"), QStringLiteral("servidor")}).exitCode, 1);
}

void TestMaintenance::conflictKinds()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    makeConflicts(root);
    QMap<QString, ConflictEntry::Kind> kinds;
    for (const ConflictEntry &conflict : conflictsFrom(status(root))) {
        kinds.insert(conflict.path, conflict.kind);
    }
    QCOMPARE(kinds.size(), 4);
    QCOMPARE(kinds.value(QStringLiteral("ambos.txt")), ConflictEntry::Kind::BothModified);
    QCOMPARE(kinds.value(QStringLiteral("novo.txt")), ConflictEntry::Kind::BothAdded);
    QCOMPARE(kinds.value(QStringLiteral("apagado-la.txt")), ConflictEntry::Kind::DeletedByThem);
    QCOMPARE(kinds.value(QStringLiteral("apagado-aqui.txt")), ConflictEntry::Kind::DeletedByUs);

    ConflictEntry removed;
    removed.kind = ConflictEntry::Kind::DeletedByThem;
    QVERIFY(!removed.canUseMergeTool());
    QVERIFY(removed.canKeep());
}

void TestMaintenance::mergeToolResolvesAndLeavesNoBackup()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    makeConflicts(root);
    // A stand-in for KDiff3: takes the server's version, as a user would.
    GIT_OK(root, {QStringLiteral("config"), QStringLiteral("merge.tool"), QStringLiteral("deteste")});
    GIT_OK(root, {QStringLiteral("config"), QStringLiteral("mergetool.deteste.cmd"), QStringLiteral("cp \"$REMOTE\" \"$MERGED\"")});
    GIT_OK(root, {QStringLiteral("config"), QStringLiteral("mergetool.deteste.trustExitCode"), QStringLiteral("true")});

    const ExternalTools::Configured configured = ExternalTools::parseConfig(waitFor(m_runner.run(root, ExternalTools::configQuery())).last());
    QCOMPARE(configured.mergeTool, QStringLiteral("deteste"));
    const JobOutcome outcome = waitFor(m_runner.run(root, ExternalTools::mergeTool("ambos.txt", configured)));
    QVERIFY2(outcome.succeeded, outcome.last().standardError.constData());

    QCOMPARE(read(root + QStringLiteral("/ambos.txt")), QByteArray("do servidor\n"));
    QVERIFY(!QFile::exists(root + QStringLiteral("/ambos.txt.orig")));
    bool stillConflicted = false;
    for (const ConflictEntry &conflict : conflictsFrom(status(root))) {
        stillConflicted |= conflict.path == QLatin1String("ambos.txt");
    }
    QVERIFY(!stillConflicted);
}

void TestMaintenance::keepRemoveFinishAndAbort()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    makeConflicts(root);

    // Unfinished: not every conflict is resolved yet.
    QVERIFY(!waitFor(m_runner.run(root, ConflictOperations::finishMerge())).succeeded);

    QVERIFY(writeFile(root + QStringLiteral("/ambos.txt"), "resolvido à mão\n"));
    QVERIFY(waitFor(m_runner.run(root, ConflictOperations::markResolved("ambos.txt"))).succeeded);
    QVERIFY(waitFor(m_runner.run(root, ConflictOperations::markResolved("novo.txt"))).succeeded);
    QVERIFY(waitFor(m_runner.run(root, ConflictOperations::markResolved("apagado-la.txt"))).succeeded); // "Manter o arquivo"
    QVERIFY(waitFor(m_runner.run(root, ConflictOperations::remove("apagado-aqui.txt"))).succeeded); // "Remover o arquivo"
    QVERIFY(conflictsFrom(status(root)).isEmpty());

    QVERIFY(waitFor(m_runner.run(root, ConflictOperations::finishMerge())).succeeded);
    QCOMPARE(git(root, {QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%P")}).out.trimmed().split(' ').size(), 2);
    QVERIFY(QFile::exists(root + QStringLiteral("/apagado-la.txt")));
    QVERIFY(!QFile::exists(root + QStringLiteral("/apagado-aqui.txt")));

    // Another merge, canceled.
    const QString other = makeRepository(QStringLiteral("outro"));
    makeConflicts(other);
    QVERIFY(waitFor(m_runner.run(other, ConflictOperations::abortMerge())).succeeded);
    QVERIFY(!QFile::exists(other + QStringLiteral("/.git/MERGE_HEAD")));
    QVERIFY(porcelain(other).isEmpty());
}

void TestMaintenance::toolsRespectTheUsersChoice()
{
    // Nothing configured: KDiff3 (seção 16, item 3).
    const ExternalTools::Configured none;
    QVERIFY(ExternalTools::mergeTool("a.txt", none).arguments.contains(QStringLiteral("--tool=kdiff3")));
    QVERIFY(ExternalTools::compareWithLastCommit("a.txt", none).arguments.contains(QStringLiteral("--tool=kdiff3")));
    QVERIFY(ExternalTools::mergeTool("a.txt", none).arguments.contains(QStringLiteral("mergetool.keepBackup=false")));
    QVERIFY(ExternalTools::mergeTool("a.txt", none).arguments.contains(QStringLiteral("--no-prompt")));

    // The user's own tool is respected.
    ExternalTools::Configured meld;
    meld.mergeTool = QStringLiteral("meld");
    QVERIFY(!ExternalTools::mergeTool("a.txt", meld).arguments.join(QLatin1Char(' ')).contains(QStringLiteral("--tool")));
    QVERIFY(!ExternalTools::compareWithLastCommit("a.txt", meld).arguments.join(QLatin1Char(' ')).contains(QStringLiteral("--tool")));

    GitResult config;
    config.ok = true;
    config.standardOutput = "diff.tool meld\nmerge.tool kdiff3\n";
    const ExternalTools::Configured parsed = ExternalTools::parseConfig(config);
    QCOMPARE(parsed.diffTool, QStringLiteral("meld"));
    QCOMPARE(parsed.mergeTool, QStringLiteral("kdiff3"));
}

void TestMaintenance::compareRunsTheDiffTool()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    commitFile(root, QStringLiteral("a b.txt"), "1\n");
    commitFile(root, QStringLiteral("a b.txt"), "2\n");
    QVERIFY(writeFile(root + QStringLiteral("/a b.txt"), "3\n"));
    const QString marker = m_dir->filePath(QStringLiteral("comparado"));
    GIT_OK(root, {QStringLiteral("config"), QStringLiteral("diff.tool"), QStringLiteral("deteste")});
    GIT_OK(root, {QStringLiteral("config"), QStringLiteral("difftool.deteste.cmd"), QStringLiteral("cat \"$LOCAL\" \"$REMOTE\" >> '%1'").arg(marker)});
    const ExternalTools::Configured configured = ExternalTools::parseConfig(waitFor(m_runner.run(root, ExternalTools::configQuery())).last());

    QVERIFY(waitFor(m_runner.run(root, ExternalTools::compareWithLastCommit("a b.txt", configured))).succeeded);
    QCOMPARE(read(marker), QByteArray("2\n3\n"));

    QFile::remove(marker);
    const QString parent = QString::fromUtf8(git(root, {QStringLiteral("rev-parse"), QStringLiteral("HEAD~1")}).out.trimmed());
    const QString head = QString::fromUtf8(git(root, {QStringLiteral("rev-parse"), QStringLiteral("HEAD")}).out.trimmed());
    QVERIFY(waitFor(m_runner.run(root, ExternalTools::compareInCommit(parent, head, {"a b.txt"}, configured))).succeeded);
    QCOMPARE(read(marker), QByteArray("1\n2\n"));
}

void TestMaintenance::historyInPages()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    for (int i = 0; i < HistoryOperation::pageSize + 5; ++i) {
        writeFile(root + QStringLiteral("/n.txt"), QByteArray::number(i));
        git(root, {QStringLiteral("add"), QStringLiteral("-A")});
        git(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("registro %1").arg(i)});
    }
    commitFile(root, QStringLiteral("outro.txt"), "x\n");
    GIT_OK(root, {QStringLiteral("mv"), QStringLiteral("outro.txt"), QStringLiteral("novo nome.txt")});
    GIT_OK(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("renomeado")});

    JobOutcome first = waitFor(m_runner.run(root, HistoryOperation::pageCommands(0)));
    QVERIFY(first.succeeded);
    QList<HistoryEntry> page = HistoryOperation::parsePage(first.results.at(0), first.results.at(1));
    QCOMPARE(page.size(), HistoryOperation::pageSize);
    QCOMPARE(page.at(0).commit.subject, QStringLiteral("renomeado"));
    QCOMPARE(page.at(0).files.size(), 1);
    QCOMPARE(page.at(0).files.at(0).status, 'R');
    QCOMPARE(page.at(0).files.at(0).oldPath, QStringLiteral("outro.txt"));
    QCOMPARE(page.at(0).files.at(0).path, QStringLiteral("novo nome.txt"));
    QCOMPARE(page.at(1).files.at(0).status, 'A');

    JobOutcome second = waitFor(m_runner.run(root, HistoryOperation::pageCommands(HistoryOperation::pageSize)));
    page = HistoryOperation::parsePage(second.results.at(0), second.results.at(1));
    QCOMPARE(page.size(), 7);
    QCOMPARE(page.constLast().commit.subject, QStringLiteral("registro 0"));
    QCOMPARE(page.constLast().files.at(0).status, 'A');
}

void TestMaintenance::historyOfARenamedFile()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    commitFile(root, QStringLiteral("-velho*.txt"), "linha 1\nlinha 2\nlinha 3\n");
    commitFile(root, QStringLiteral("-velho*.txt"), "linha 1\nlinha 2\nlinha 3 mudada\n");
    commitFile(root, QStringLiteral("outro.txt"), "nada\n");
    GIT_OK(root, {QStringLiteral("mv"), QStringLiteral("--"), QStringLiteral("-velho*.txt"), QStringLiteral("atual.txt")});
    GIT_OK(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("renomeado")});

    const JobOutcome outcome = waitFor(m_runner.run(root, HistoryOperation::pageCommands(0, QStringLiteral("atual.txt"), true)));
    QVERIFY(outcome.succeeded);
    const QList<HistoryEntry> page = HistoryOperation::parsePage(outcome.results.at(0), outcome.results.at(1));
    QCOMPARE(page.size(), 3);
    // Each commit says what the file was called then.
    QCOMPARE(page.at(0).files.at(0).path, QStringLiteral("atual.txt"));
    QCOMPARE(page.at(2).files.at(0).path, QStringLiteral("-velho*.txt"));
}

void TestMaintenance::restoreAnOldVersion()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    commitFile(root, QStringLiteral("texto.txt"), "versão 1\n");
    const QString first = QString::fromUtf8(git(root, {QStringLiteral("rev-parse"), QStringLiteral("HEAD")}).out.trimmed());
    commitFile(root, QStringLiteral("texto.txt"), "versão 2\n");

    QVERIFY(waitFor(m_runner.run(root, HistoryOperation::restoreCommand(first, "texto.txt"))).succeeded);
    QCOMPARE(read(root + QStringLiteral("/texto.txt")), QByteArray("versão 1\n"));
    // A pending change, which can still be discarded.
    QCOMPARE(porcelain(root), QStringList{QStringLiteral(" M texto.txt")});
}

void TestMaintenance::discardSendsToTrashFirst()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    for (const char *name : {"alterado.txt", "apagado.txt", "velho.txt", "pasta/interno.txt"}) {
        commitFile(root, QLatin1String(name), QByteArray("registrado ") + name + '\n');
    }
    QVERIFY(writeFile(root + QStringLiteral("/alterado.txt"), "trabalho atual\n"));
    QVERIFY(QFile::remove(root + QStringLiteral("/apagado.txt")));
    GIT_OK(root, {QStringLiteral("mv"), QStringLiteral("velho.txt"), QStringLiteral("novo.txt")});
    QVERIFY(writeFile(root + QStringLiteral("/preparado.txt"), "novo preparado\n"));
    GIT_OK(root, {QStringLiteral("add"), QStringLiteral("preparado.txt")});
    QVERIFY(writeFile(root + QStringLiteral("/solto.txt"), "novo solto\n"));
    QVERIFY(writeFile(root + QStringLiteral("/pasta nova/a.txt"), "pasta nova\n"));
    QVERIFY(writeFile(root + QStringLiteral("/pasta/interno.txt"), "mudado\n"));

    const RepositoryStatus current = status(root);
    const DiscardPlan plan = DiscardOperation::plan(root, DiscardOperation::entriesUnder(current, QString()), true);

    // What the app's Trash does (KIO), here a plain folder.
    const QString trash = m_dir->filePath(QStringLiteral("lixeira"));
    QDir().mkpath(trash);
    int index = 0;
    for (const QString &path : plan.toTrash) {
        QVERIFY2(QFile::rename(path, trash + QStringLiteral("/%1").arg(index++)), qPrintable(path));
    }
    const JobOutcome restored = waitFor(m_runner.run(root, DiscardOperation::restoreCommands(plan)));
    QVERIFY2(restored.succeeded, restored.last().standardError.constData());

    QVERIFY2(porcelain(root).isEmpty(), qPrintable(porcelain(root).join(QLatin1Char('|'))));
    QCOMPARE(read(root + QStringLiteral("/alterado.txt")), QByteArray("registrado alterado.txt\n"));
    QVERIFY(QFile::exists(root + QStringLiteral("/apagado.txt")));
    QVERIFY(QFile::exists(root + QStringLiteral("/velho.txt")));
    QVERIFY(!QFile::exists(root + QStringLiteral("/novo.txt")));
    // Nothing lost: every current content is in the Trash.
    QStringList inTrash;
    for (const QFileInfo &file : QDir(trash).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot)) {
        inTrash << QString::fromUtf8(file.isDir() ? QByteArray("pasta") : read(file.absoluteFilePath()).trimmed());
    }
    inTrash.sort();
    QCOMPARE(inTrash,
             (QStringList{QStringLiteral("mudado"),
                          QStringLiteral("novo preparado"),
                          QStringLiteral("novo solto"),
                          QStringLiteral("pasta"),
                          QStringLiteral("registrado velho.txt"),
                          QStringLiteral("trabalho atual")}));

    // Only a folder: what is under it, nothing else.
    QVERIFY(writeFile(root + QStringLiteral("/pasta/interno.txt"), "de novo\n"));
    QVERIFY(writeFile(root + QStringLiteral("/alterado.txt"), "fora da pasta\n"));
    const QList<StatusEntry> underFolder = DiscardOperation::entriesUnder(status(root), QStringLiteral("pasta"));
    QCOMPARE(underFolder.size(), 1);
    QCOMPARE(underFolder.constFirst().path, QStringLiteral("pasta/interno.txt"));
}

void TestMaintenance::discardWithoutCommits()
{
    const QString root = makeRepository(QStringLiteral("novo"));
    QVERIFY(writeFile(root + QStringLiteral("/preparado.txt"), "p\n"));
    GIT_OK(root, {QStringLiteral("add"), QStringLiteral("preparado.txt")});

    const DiscardPlan plan = DiscardOperation::plan(root, status(root).entries, false);
    QCOMPARE(plan.toTrash.size(), 1);
    QVERIFY(QFile::rename(plan.toTrash.constFirst(), m_dir->filePath(QStringLiteral("na-lixeira.txt"))));
    QVERIFY(waitFor(m_runner.run(root, DiscardOperation::restoreCommands(plan))).succeeded);
    QVERIFY(porcelain(root).isEmpty());
}

void TestMaintenance::gitignorePatterns()
{
    QCOMPARE(GitIgnore::patternForPath(QStringLiteral("build"), true), QStringLiteral("/build/"));
    QCOMPARE(GitIgnore::patternForPath(QStringLiteral("docs/rascunho*.md"), false), QStringLiteral("/docs/rascunho\\*.md"));
    QCOMPARE(GitIgnore::patternForPath(QStringLiteral("#notas"), false), QStringLiteral("/#notas"));
    QCOMPARE(GitIgnore::patternForPath(QStringLiteral("!importante"), false), QStringLiteral("/!importante"));
    QCOMPARE(GitIgnore::patternForPath(QStringLiteral("espaço "), false), QStringLiteral("/espaço\\ "));
    QVERIFY(GitIgnore::patternForPath(QStringLiteral("quebra\nlinha"), false).isEmpty());
    QCOMPARE(GitIgnore::patternForExtension(QStringLiteral("pasta/video.MP4")), QStringLiteral("*.MP4"));
    QVERIFY(GitIgnore::patternForExtension(QStringLiteral(".env")).isEmpty());
    QVERIFY(GitIgnore::patternForExtension(QStringLiteral("Makefile")).isEmpty());

    // The pattern does what it says: git agrees.
    const QString root = makeRepository(QStringLiteral("repo"));
    const QString gitignore = root + QStringLiteral("/.gitignore");
    QVERIFY(writeFile(gitignore, "*.log")); // no final line break
    for (const QString &name : {QStringLiteral("docs/rascunho*.md"), QStringLiteral("#notas"), QStringLiteral("espaço ")}) {
        QVERIFY(GitIgnore::append(gitignore, GitIgnore::patternForPath(name, false)));
        QVERIFY(writeFile(root + QLatin1Char('/') + name, "x\n"));
    }
    QVERIFY(GitIgnore::append(gitignore, QStringLiteral("/#notas"))); // already there: not repeated
    QVERIFY(writeFile(root + QStringLiteral("/docs/rascunho-outro.md"), "x\n"));
    QCOMPARE(read(gitignore), QByteArray("*.log\n/docs/rascunho\\*.md\n/#notas\n/espaço\\ \n"));
    QCOMPARE(porcelain(root), (QStringList{QStringLiteral("?? .gitignore"), QStringLiteral("?? docs/rascunho-outro.md")}));
}

void TestMaintenance::ignoreATrackedFile()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    commitFile(root, QStringLiteral("config.local"), "segredo\n");
    QVERIFY(!waitFor(m_runner.run(root, GitIgnore::trackedQuery("config.local"))).last().standardOutput.isEmpty());
    QVERIFY(waitFor(m_runner.run(root, GitIgnore::trackedQuery("nao-existe"))).last().standardOutput.isEmpty());

    QVERIFY(GitIgnore::append(root + QStringLiteral("/.gitignore"), GitIgnore::patternForPath(QStringLiteral("config.local"), false)));
    QVERIFY(waitFor(m_runner.run(root, GitIgnore::stopTrackingCommand("config.local"))).succeeded);
    // Out of git, still on disk.
    QVERIFY(QFile::exists(root + QStringLiteral("/config.local")));
    QCOMPARE(porcelain(root), (QStringList{QStringLiteral("?? .gitignore"), QStringLiteral("D  config.local")}));
}

void TestMaintenance::ignoreAfterUndoingTheFirstCommit()
{
    // The way to keep an internal document out of the first send: undo the
    // first commit (not sent yet), then ignore the file and stop keeping it.
    const QString root = makeRepository(QStringLiteral("repo"));
    commitFile(root, QStringLiteral("specs.md"), "versão 1\n");
    QVERIFY(writeFile(root + QStringLiteral("/specs.md"), "versão 2\n"));
    QVERIFY(waitFor(m_runner.run(root, UndoLastCommitOperation::command(false))).succeeded);
    QVERIFY(writeFile(root + QStringLiteral("/specs.md"), "versão 3\n")); // the index now differs from the file

    QVERIFY(GitIgnore::append(root + QStringLiteral("/.gitignore"), GitIgnore::patternForPath(QStringLiteral("specs.md"), false)));
    const JobOutcome stopped = waitFor(m_runner.run(root, GitIgnore::stopTrackingCommand("specs.md")));
    QVERIFY2(stopped.succeeded, stopped.last().standardError.constData());
    QCOMPARE(read(root + QStringLiteral("/specs.md")), QByteArray("versão 3\n")); // untouched on disk
    QCOMPARE(porcelain(root), QStringList{QStringLiteral("?? .gitignore")}); // out of the list
}

QTEST_GUILESS_MAIN(TestMaintenance)

#include "tst_maintenance.moc"
