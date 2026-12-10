#include "window/contextbar.h"

#include <QLabel>
#include <QSignalSpy>
#include <QTest>

using namespace Waypoint;

namespace
{
RepoContext context(RepoContext::Kind kind)
{
    RepoContext result;
    result.kind = kind;
    result.folder = QStringLiteral("/home/ana/projeto/docs");
    if (kind == RepoContext::Kind::WorkTree) {
        result.root = QStringLiteral("/home/ana/projeto");
        result.gitDir = QStringLiteral("/home/ana/projeto/.git");
    }
    return result;
}

RepositoryStatus status(int ahead = 0)
{
    RepositoryStatus result;
    result.valid = true;
    result.branch.head = QStringLiteral("main");
    result.branch.oid = QStringLiteral("abc");
    result.branch.upstream = QStringLiteral("origin/main");
    result.branch.hasAheadBehind = true;
    result.branch.ahead = ahead;
    return result;
}
} // namespace

/** The context bar and the edge cases of specs.md, seção 7.1. */
class TestContextBar : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void repository();
    void repositoryWithoutCommitsAndDetached();
    void nestedAndSubmodule();
    void ignoredFolder();
    void outside();
    void bareAndGitDir();
    void dubiousOwnershipOffersTrust();
    void namesAreShownAsPlainText();
};

void TestContextBar::repository()
{
    ContextBar bar;
    const RepositoryStatus state = status(1);
    bar.showContext(context(RepoContext::Kind::WorkTree), &state, 3, false);
    QCOMPARE(bar.titleText(), QStringLiteral("Repository: projeto · Branch: main"));
    QCOMPARE(bar.detailText(), QStringLiteral("3 pending changes · 1 commit not sent"));
    QVERIFY(!bar.isMessageVisible());

    bar.showContext(context(RepoContext::Kind::WorkTree), &state, 0, false);
    QVERIFY(bar.detailText().startsWith(QStringLiteral("No pending changes")));

    bar.showContext(context(RepoContext::Kind::WorkTree), nullptr, 0, false);
    QVERIFY(bar.titleText().startsWith(QStringLiteral("Repository: projeto")));

    bar.showContext(context(RepoContext::Kind::WorkTree), &state, 0, true);
    QVERIFY(bar.detailText().contains(QStringLiteral("Could not read")));
}

void TestContextBar::repositoryWithoutCommitsAndDetached()
{
    ContextBar bar;
    RepositoryStatus state = status();
    state.branch.initial = true;
    bar.showContext(context(RepoContext::Kind::WorkTree), &state, 1, false);
    QVERIFY(bar.titleText().contains(QStringLiteral("main (no commits yet)")));

    state = status();
    state.branch.detached = true;
    state.branch.head.clear();
    bar.showContext(context(RepoContext::Kind::WorkTree), &state, 0, false);
    QVERIFY(bar.titleText().contains(QStringLiteral("none")));
}

void TestContextBar::nestedAndSubmodule()
{
    ContextBar bar;
    const RepositoryStatus state = status();
    RepoContext nested = context(RepoContext::Kind::WorkTree);
    nested.nested = true;
    nested.superproject = QStringLiteral("/home/ana/maior");
    bar.showContext(nested, &state, 0, false);
    QVERIFY(bar.detailText().contains(QStringLiteral("Inside the repository maior")));

    nested.submodule = true;
    bar.showContext(nested, &state, 0, false);
    QVERIFY(bar.detailText().contains(QStringLiteral("Submodule of maior")));
}

void TestContextBar::ignoredFolder()
{
    ContextBar bar;
    const RepositoryStatus state = status();
    RepoContext ignored = context(RepoContext::Kind::WorkTree);
    ignored.folderIgnored = true;
    bar.showContext(ignored, &state, 0, false);
    QVERIFY(bar.isMessageVisible());
    QVERIFY(bar.messageText().contains(QStringLiteral(".gitignore")));
}

void TestContextBar::outside()
{
    ContextBar bar;
    bar.showContext(context(RepoContext::Kind::Outside), nullptr, 0, false);
    QCOMPARE(bar.titleText(), QStringLiteral("This folder is not in a repository."));
    QVERIFY(!bar.isMessageVisible());
}

void TestContextBar::bareAndGitDir()
{
    ContextBar bar;
    bar.showContext(context(RepoContext::Kind::Bare), nullptr, 0, false);
    QVERIFY(bar.isMessageVisible());
    QVERIFY(bar.messageText().contains(QStringLiteral("bare")));

    bar.showContext(context(RepoContext::Kind::InsideGitDir), nullptr, 0, false);
    QVERIFY(bar.messageText().contains(QStringLiteral(".git")));
    QVERIFY(!bar.isTrustOffered());
}

void TestContextBar::dubiousOwnershipOffersTrust()
{
    ContextBar bar;
    RepoContext dubious = context(RepoContext::Kind::DubiousOwnership);
    dubious.dubiousPath = QStringLiteral("/media/ana/PENDRIVE/projeto");
    dubious.errorDetail = QStringLiteral("fatal: detected dubious ownership in repository at '/media/ana/PENDRIVE/projeto'");
    bar.showContext(dubious, nullptr, 0, false);
    QVERIFY(bar.isMessageVisible());
    QVERIFY(bar.messageText().contains(QStringLiteral("another user")));
    QVERIFY(bar.isTrustOffered());

    // Going somewhere else removes the offer.
    bar.showContext(context(RepoContext::Kind::Outside), nullptr, 0, false);
    QVERIFY(!bar.isTrustOffered());
}

void TestContextBar::namesAreShownAsPlainText()
{
    ContextBar bar;
    RepositoryStatus state = status();
    state.branch.head = QStringLiteral("<b>ramo</b>");
    RepoContext repo = context(RepoContext::Kind::WorkTree);
    repo.root = QStringLiteral("/tmp/<i>nome");
    bar.showContext(repo, &state, 0, false);
    QCOMPARE(bar.titleText(), QStringLiteral("Repository: <i>nome · Branch: <b>ramo</b>"));
    bool found = false;
    const QList<QLabel *> labels = bar.findChildren<QLabel *>();
    for (const QLabel *label : labels) {
        if (label->text() == bar.titleText()) {
            QCOMPARE(label->textFormat(), Qt::PlainText); // never read as HTML
            found = true;
        }
    }
    QVERIFY(found);
}

QTEST_MAIN(TestContextBar)

#include "tst_contextbar.moc"
