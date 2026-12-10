#include "i18n/languagedialog.h"
#include "i18n/translationcatalog.h"

#include <KLocalizedString>

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

using namespace Waypoint;

namespace
{
// A domain of its own, so the test never touches the app's real catalogs.
const QString testDomain = QStringLiteral("br-waypoint-test");

bool writeFile(const QString &path, const QByteArray &content)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(content) == content.size();
}

bool writePo(const QString &path, const QString &language, const QString &translation)
{
    const QByteArray po = "msgid \"\"\n"
                          "msgstr \"\"\n"
                          "\"Content-Type: text/plain; charset=UTF-8\\n\"\n"
                          "\"Language: "
        + language.toUtf8()
        + "\\n\"\n"
          "\"Plural-Forms: nplurals=2; plural=(n != 1);\\n\"\n"
          "\n"
          "msgid \"Hello\"\n"
          "msgstr \""
        + translation.toUtf8() + "\"\n";
    return writeFile(path, po);
}

bool compileMo(const QString &po, const QString &mo)
{
    QDir().mkpath(QFileInfo(mo).absolutePath());
    return QProcess::execute(QStringLiteral("msgfmt"), {QStringLiteral("--check-format"), QStringLiteral("-o"), mo, QStringLiteral("--"), po}) == 0;
}

bool setModified(const QString &path, const QDateTime &time)
{
    QFile file(path);
    return file.open(QIODevice::ReadWrite) && file.setFileTime(time, QFileDevice::FileModificationTime);
}

QStringList codesOf(const TranslationCatalogResult &result)
{
    QStringList codes;
    for (const TranslationLanguage &language : result.languages) {
        codes.append(language.code);
    }
    return codes;
}

QString translate(const QString &catalogDir, const QString &language)
{
    KLocalizedString::addDomainLocaleDir(testDomain.toUtf8(), catalogDir);
    return ki18nd(testDomain.toUtf8().constData(), "Hello").toString(QStringList{language});
}
} // namespace

/**
 * specs.md, seções 10.2 e 17.1: a .mo and a .po dropped in the user folder
 * show up without recompiling the app; a broken .po does not bring it down.
 */
class TestTranslationCatalog : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void moAndPoAreFoundWithoutRecompiling();
    void userFolderWinsOverSystemFolder();
    void newerPoWinsOverMo();
    void brokenPoIsIgnored();
    void brokenPoFallsBackToMo();
    void brokenMoIsIgnored();
    void invalidCodesAreIgnored();
    void removedLanguageLeavesTheCatalog();
    void selectorListsFoundLanguages();
    void nativeNames();
    void shippedTranslationsCompile();
    void shippedPortugueseIsUsed();

private:
    QString userDir() const;
    QString systemDir() const;
    QString cacheDir() const;
    TranslationCatalogResult prepare() const;

    std::unique_ptr<QTemporaryDir> m_root;
    QTemporaryDir m_shippedCache;
    TranslationCatalogResult m_shipped;
};

void TestTranslationCatalog::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QVERIFY2(!QStandardPaths::findExecutable(QStringLiteral("msgfmt")).isEmpty(), "msgfmt (package gettext) is required");

    // The app's real domain, from source/po, which has the same layout as a
    // locales folder (<code>/br-waypoint.po).
    KLocalizedString::setApplicationDomain(QByteArrayLiteral("br-waypoint"));
    QVERIFY(m_shippedCache.isValid());
    m_shipped = TranslationCatalog::prepare({QStringLiteral(PO_SOURCE_DIR)}, m_shippedCache.path(), TranslationCatalog::domain());
    KLocalizedString::addDomainLocaleDir(QByteArrayLiteral("br-waypoint"), m_shipped.catalogDir);
}

void TestTranslationCatalog::init()
{
    m_root = std::make_unique<QTemporaryDir>();
    QVERIFY(m_root->isValid());
}

QString TestTranslationCatalog::userDir() const
{
    return m_root->filePath(QStringLiteral("user/locales"));
}

QString TestTranslationCatalog::systemDir() const
{
    return m_root->filePath(QStringLiteral("opt/locales"));
}

QString TestTranslationCatalog::cacheDir() const
{
    return m_root->filePath(QStringLiteral("cache/locales"));
}

TranslationCatalogResult TestTranslationCatalog::prepare() const
{
    return TranslationCatalog::prepare({userDir(), systemDir()}, cacheDir(), testDomain);
}

void TestTranslationCatalog::moAndPoAreFoundWithoutRecompiling()
{
    // de: text .po in the user folder
    QVERIFY(writePo(userDir() + QStringLiteral("/de/br-waypoint-test.po"), QStringLiteral("de"), QStringLiteral("Hallo")));
    // fr: compiled .mo in the user folder
    const QString frPo = m_root->filePath(QStringLiteral("src/fr.po"));
    QVERIFY(writePo(frPo, QStringLiteral("fr"), QStringLiteral("Bonjour")));
    QVERIFY(compileMo(frPo, userDir() + QStringLiteral("/fr/LC_MESSAGES/br-waypoint-test.mo")));
    // it: compiled .mo in the system folder
    const QString itPo = m_root->filePath(QStringLiteral("src/it.po"));
    QVERIFY(writePo(itPo, QStringLiteral("it"), QStringLiteral("Ciao")));
    QVERIFY(compileMo(itPo, systemDir() + QStringLiteral("/it/LC_MESSAGES/br-waypoint-test.mo")));

    const TranslationCatalogResult result = prepare();
    QCOMPARE(codesOf(result), (QStringList{QStringLiteral("de"), QStringLiteral("fr"), QStringLiteral("it")}));
    QVERIFY(result.problems.isEmpty());

    QCOMPARE(translate(result.catalogDir, QStringLiteral("de")), QStringLiteral("Hallo"));
    QCOMPARE(translate(result.catalogDir, QStringLiteral("fr")), QStringLiteral("Bonjour"));
    QCOMPARE(translate(result.catalogDir, QStringLiteral("it")), QStringLiteral("Ciao"));
}

void TestTranslationCatalog::userFolderWinsOverSystemFolder()
{
    QVERIFY(writePo(userDir() + QStringLiteral("/de/br-waypoint-test.po"), QStringLiteral("de"), QStringLiteral("Hallo")));
    const QString systemPo = m_root->filePath(QStringLiteral("src/de.po"));
    QVERIFY(writePo(systemPo, QStringLiteral("de"), QStringLiteral("Servus")));
    QVERIFY(compileMo(systemPo, systemDir() + QStringLiteral("/de/LC_MESSAGES/br-waypoint-test.mo")));

    const TranslationCatalogResult result = prepare();
    QCOMPARE(codesOf(result), QStringList{QStringLiteral("de")});
    QVERIFY(result.languages.constFirst().sourceFile.startsWith(userDir()));
}

void TestTranslationCatalog::newerPoWinsOverMo()
{
    const QString code = userDir() + QStringLiteral("/de");
    const QString oldPo = m_root->filePath(QStringLiteral("src/old.po"));
    QVERIFY(writePo(oldPo, QStringLiteral("de"), QStringLiteral("Alt")));
    QVERIFY(compileMo(oldPo, code + QStringLiteral("/LC_MESSAGES/br-waypoint-test.mo")));
    QVERIFY(setModified(code + QStringLiteral("/LC_MESSAGES/br-waypoint-test.mo"), QDateTime::currentDateTime().addDays(-1)));
    QVERIFY(writePo(code + QStringLiteral("/br-waypoint-test.po"), QStringLiteral("de"), QStringLiteral("Neu")));

    const TranslationCatalogResult result = prepare();
    QCOMPARE(codesOf(result), QStringList{QStringLiteral("de")});
    QVERIFY(result.languages.constFirst().sourceFile.endsWith(QStringLiteral(".po")));
}

void TestTranslationCatalog::brokenPoIsIgnored()
{
    QVERIFY(writeFile(userDir() + QStringLiteral("/it/br-waypoint-test.po"), "msgid \"Hello\"\nthis is not a po file\n"));
    QVERIFY(writePo(userDir() + QStringLiteral("/de/br-waypoint-test.po"), QStringLiteral("de"), QStringLiteral("Hallo")));

    const TranslationCatalogResult result = prepare();
    QCOMPARE(codesOf(result), QStringList{QStringLiteral("de")});
    QCOMPARE(result.problems.size(), 1);
    QVERIFY(result.problems.constFirst().file.endsWith(QStringLiteral("/it/br-waypoint-test.po")));
    QVERIFY(!result.problems.constFirst().detail.isEmpty());
    QVERIFY(!QFileInfo::exists(cacheDir() + QStringLiteral("/it")));
}

void TestTranslationCatalog::brokenPoFallsBackToMo()
{
    const QString code = userDir() + QStringLiteral("/it");
    const QString goodPo = m_root->filePath(QStringLiteral("src/it.po"));
    QVERIFY(writePo(goodPo, QStringLiteral("it"), QStringLiteral("Ciao")));
    QVERIFY(compileMo(goodPo, code + QStringLiteral("/LC_MESSAGES/br-waypoint-test.mo")));
    QVERIFY(setModified(code + QStringLiteral("/LC_MESSAGES/br-waypoint-test.mo"), QDateTime::currentDateTime().addDays(-1)));
    QVERIFY(writeFile(code + QStringLiteral("/br-waypoint-test.po"), "garbage\n"));

    const TranslationCatalogResult result = prepare();
    QCOMPARE(codesOf(result), QStringList{QStringLiteral("it")});
    QVERIFY(result.languages.constFirst().sourceFile.endsWith(QStringLiteral(".mo")));
    QCOMPARE(result.problems.size(), 1);
    QCOMPARE(translate(result.catalogDir, QStringLiteral("it")), QStringLiteral("Ciao"));
}

void TestTranslationCatalog::brokenMoIsIgnored()
{
    QVERIFY(writeFile(userDir() + QStringLiteral("/ja/LC_MESSAGES/br-waypoint-test.mo"), "not a catalog at all, just text"));

    const TranslationCatalogResult result = prepare();
    QVERIFY(result.languages.isEmpty());
    QCOMPARE(result.problems.size(), 1);
}

void TestTranslationCatalog::invalidCodesAreIgnored()
{
    for (const QString &name : {QStringLiteral("not-a-code"), QStringLiteral("pt.BR"), QStringLiteral("DE"), QStringLiteral("x")}) {
        QVERIFY(writePo(userDir() + QLatin1Char('/') + name + QStringLiteral("/br-waypoint-test.po"), name, QStringLiteral("Hallo")));
    }
    QVERIFY(writePo(userDir() + QStringLiteral("/sr@latin/br-waypoint-test.po"), QStringLiteral("sr@latin"), QStringLiteral("Zdravo")));

    const TranslationCatalogResult result = prepare();
    QCOMPARE(codesOf(result), QStringList{QStringLiteral("sr@latin")});
}

void TestTranslationCatalog::removedLanguageLeavesTheCatalog()
{
    QVERIFY(writePo(userDir() + QStringLiteral("/de/br-waypoint-test.po"), QStringLiteral("de"), QStringLiteral("Hallo")));
    QCOMPARE(codesOf(prepare()), QStringList{QStringLiteral("de")});

    QVERIFY(QDir(userDir() + QStringLiteral("/de")).removeRecursively());
    QVERIFY(codesOf(prepare()).isEmpty());
    QVERIFY(!QFileInfo::exists(cacheDir() + QStringLiteral("/de")));
}

void TestTranslationCatalog::selectorListsFoundLanguages()
{
    QVERIFY(writePo(userDir() + QStringLiteral("/de/br-waypoint-test.po"), QStringLiteral("de"), QStringLiteral("Hallo")));
    QVERIFY(writePo(userDir() + QStringLiteral("/ja/br-waypoint-test.po"), QStringLiteral("ja"), QStringLiteral("こんにちは")));

    const LanguageDialog dialog(prepare());
    const QStringList offered = dialog.offeredCodes();
    QCOMPARE(offered.constFirst(), QString()); // "System default"
    QVERIFY(offered.contains(QStringLiteral("en")));
    QVERIFY(offered.contains(QStringLiteral("de")));
    QVERIFY(offered.contains(QStringLiteral("ja")));
    QCOMPARE(offered.size(), 4);
}

void TestTranslationCatalog::nativeNames()
{
    QCOMPARE(TranslationCatalog::nativeName(QStringLiteral("en")), QStringLiteral("English"));
    QCOMPARE(TranslationCatalog::nativeName(QStringLiteral("de")), QStringLiteral("Deutsch"));
    QCOMPARE(TranslationCatalog::nativeName(QStringLiteral("ja")), QStringLiteral("日本語"));
    QVERIFY(TranslationCatalog::nativeName(QStringLiteral("pt_BR")).startsWith(QStringLiteral("Português")));
    QVERIFY(TranslationCatalog::nativeName(QStringLiteral("pt_BR")).contains(QStringLiteral("Brasil"), Qt::CaseInsensitive));
    // Unknown code: shown as is.
    QCOMPARE(TranslationCatalog::nativeName(QStringLiteral("qqq")), QStringLiteral("qqq"));
}

void TestTranslationCatalog::shippedTranslationsCompile()
{
    // Every .po shipped in source/po compiles and has no fuzzy entry, which
    // msgfmt would silently drop (specs.md, seção 10.5).
    QDirIterator it(QStringLiteral(PO_SOURCE_DIR), {QStringLiteral("br-waypoint.po")}, QDir::Files, QDirIterator::Subdirectories);
    int count = 0;
    while (it.hasNext()) {
        const QString po = it.next();
        ++count;
        QFile file(po);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray content = file.readAll();
        QVERIFY2(!content.contains("#, fuzzy") && !content.contains(", fuzzy"), qPrintable(po));
        QVERIFY2(compileMo(po, m_root->filePath(QStringLiteral("shipped/%1.mo").arg(count))), qPrintable(po));
    }
    QVERIFY(count >= 1);
}

void TestTranslationCatalog::shippedPortugueseIsUsed()
{
    // Registered in initTestCase(), before any i18n() call, as main.cpp does:
    // KI18n caches a catalog lookup, so registering later would come too late.
    QVERIFY(m_shipped.hasLanguage(QStringLiteral("pt_BR")));
    QVERIFY(m_shipped.problems.isEmpty());

    const QStringList portuguese{QStringLiteral("pt_BR")};
    QCOMPARE(ki18ndc("br-waypoint", "@action:inmenu File", "New &Tab").toString(portuguese), QStringLiteral("Nova &aba"));
    QCOMPARE(ki18ndc("br-waypoint", "@item one-letter marker for a modified file", "M").toString(portuguese), QStringLiteral("A"));
    QCOMPARE(ki18ndcp("br-waypoint",
                      "@info",
                      "A translation file could not be loaded and was ignored: %2",
                      "%1 translation files could not be loaded and were ignored: %2")
                 .subs(2)
                 .subs(QStringLiteral("x.po, y.po"))
                 .toString(portuguese),
             QStringLiteral("2 arquivos de tradução não puderam ser carregados e foram ignorados: x.po, y.po"));
}

QTEST_MAIN(TestTranslationCatalog)

#include "tst_translationcatalog.moc"
