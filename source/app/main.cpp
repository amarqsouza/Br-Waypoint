#include "i18n/languagesettings.h"
#include "i18n/translationcatalog.h"
#include "window/mainwindow.h"

#include <KAboutData>
#include <KColorSchemeManager>
#include <KLocalizedString>

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QUrl>

#include <cstdio>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    // Translations (specs.md, seção 10.2). Order matters: the catalog is found
    // and registered, and the language is applied, before the first i18n() call.
    KLocalizedString::setApplicationDomain(QByteArrayLiteral("br-waypoint"));
    const Waypoint::TranslationCatalogResult translations =
        Waypoint::TranslationCatalog::prepare(Waypoint::TranslationCatalog::defaultSearchDirs(), Waypoint::TranslationCatalog::defaultCacheDir());
    KLocalizedString::addDomainLocaleDir(QByteArrayLiteral("br-waypoint"), translations.catalogDir);
    Waypoint::LanguageSettings::apply(translations);
    for (const Waypoint::TranslationProblem &problem : translations.problems) {
        // Also in the command log, where msgfmt's own message is (seção 10.2).
        std::fprintf(stderr, "br-waypoint: translation ignored: %s: %s\n", qUtf8Printable(problem.file), qUtf8Printable(problem.detail));
    }

    KAboutData about(QStringLiteral("br-waypoint"),
                     QStringLiteral("Br Waypoint"),
                     QStringLiteral(BR_WAYPOINT_VERSION),
                     i18nc("@info application description", "Client for Git"),
                     KAboutLicense::GPL_V3);
    // GPL-3.0-or-later, decided on 10/12/2026 (specs.md, seção 16, item 2).
    about.setLicense(KAboutLicense::GPL_V3, KAboutLicense::OrLaterVersions);
    about.setDesktopFileName(QStringLiteral("com.br_os.waypoint"));
    KAboutData::setApplicationData(about);
    QApplication::setWindowIcon(QIcon::fromTheme(QStringLiteral("com.br_os.waypoint"), QIcon(QStringLiteral(":/icons/com.br_os.waypoint.svg"))));

    // Applies the saved color scheme before any window is shown (specs.md, seção 6.5).
    KColorSchemeManager::instance();

    QCommandLineParser parser;
    about.setupCommandLine(&parser);
    parser.addPositionalArgument(QStringLiteral("path"), i18nc("@info:shell", "Folder to open."), QStringLiteral("[path]"));
    // specs.md, seção 5.4: used by the Dolphin entries and, later, by BrMark.
    const QCommandLineOption sendOption(QStringLiteral("send"), i18nc("@info:shell", "Open the Send dialog for the repository of the path."));
    parser.addOption(sendOption);
    parser.process(app);
    about.processCommandLine(&parser);

    QUrl startUrl = QUrl::fromLocalFile(QDir::homePath());
    const QStringList arguments = parser.positionalArguments();
    if (!arguments.isEmpty()) {
        startUrl = QUrl::fromUserInput(arguments.constFirst(), QDir::currentPath(), QUrl::AssumeLocalFile);
        // A file (from the Dolphin menu, seção 7.10): its folder.
        if (startUrl.isLocalFile() && QFileInfo(startUrl.toLocalFile()).isFile()) {
            startUrl = QUrl::fromLocalFile(QFileInfo(startUrl.toLocalFile()).absolutePath());
        }
    }

    auto *window = new Waypoint::MainWindow(startUrl, translations);
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->show();
    window->checkFirstUse();
    if (parser.isSet(sendOption)) {
        window->requestSendDialog();
    }
    return app.exec();
}
