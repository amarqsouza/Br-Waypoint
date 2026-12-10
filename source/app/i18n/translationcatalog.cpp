#include "translationcatalog.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include "runner/commandlog.h"

#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QtEndian>

#include <algorithm>

namespace Waypoint
{

namespace
{
constexpr int msgfmtTimeoutMs = 30000;
constexpr qint64 moHeaderSize = 28;

/** Checks the GNU gettext magic number, so a damaged file is ignored instead of loaded. */
bool looksLikeMo(const QString &path, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        *error = file.errorString();
        return false;
    }
    const QByteArray header = file.read(moHeaderSize);
    if (header.size() < moHeaderSize) {
        *error = QStringLiteral("file too short to be a .mo catalog");
        return false;
    }
    const quint32 magic = qFromLittleEndian<quint32>(header.constData());
    if (magic != 0x950412deU && magic != 0xde120495U) {
        *error = QStringLiteral("not a .mo catalog (unknown magic number)");
        return false;
    }
    return true;
}

bool replaceFile(const QString &partial, const QString &target, QString *error)
{
    QFile::remove(target);
    if (!QFile::rename(partial, target)) {
        *error = QStringLiteral("could not write %1").arg(target);
        QFile::remove(partial);
        return false;
    }
    return true;
}

bool compilePo(const QString &msgfmt, const QString &po, const QString &target, QString *error)
{
    const QString partial = target + QStringLiteral(".part");
    QFile::remove(partial);

    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));

    QProcess process;
    process.setProcessEnvironment(environment);
    process.setProcessChannelMode(QProcess::MergedChannels);
    // Arguments as a list, with "--" before the file name (specs.md, P5).
    const QStringList arguments{QStringLiteral("--check-format"), QStringLiteral("-o"), partial, QStringLiteral("--"), po};
    process.start(msgfmt, arguments);
    // The command log of the session (seção 10.2): a broken .po shows there.
    GitResult logged;
    const auto record = [&] {
        CommandLog::instance()->recordProgram(QString(), msgfmt, arguments, logged, true);
    };
    if (!process.waitForStarted()) {
        *error = QStringLiteral("could not run %1: %2").arg(msgfmt, process.errorString());
        logged.standardError = error->toUtf8();
        record();
        return false;
    }
    logged.started = true;
    if (!process.waitForFinished(msgfmtTimeoutMs)) {
        process.kill();
        process.waitForFinished();
        QFile::remove(partial);
        *error = QStringLiteral("%1 did not finish in time").arg(msgfmt);
        return false;
    }
    logged.exitCode = process.exitCode();
    logged.crashed = process.exitStatus() != QProcess::NormalExit;
    logged.standardError = process.readAll();
    logged.ok = !logged.crashed && logged.exitCode == 0;
    record();
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        QFile::remove(partial);
        *error = QString::fromLocal8Bit(logged.standardError).trimmed();
        if (error->isEmpty()) {
            *error = QStringLiteral("%1 failed with exit code %2").arg(msgfmt).arg(process.exitCode());
        }
        return false;
    }
    if (!looksLikeMo(partial, error)) {
        QFile::remove(partial);
        return false;
    }
    return replaceFile(partial, target, error);
}

bool copyMo(const QString &mo, const QString &target, QString *error)
{
    if (!looksLikeMo(mo, error)) {
        return false;
    }
    const QString partial = target + QStringLiteral(".part");
    QFile::remove(partial);
    if (!QFile::copy(mo, partial)) {
        *error = QStringLiteral("could not copy to %1").arg(partial);
        return false;
    }
    return replaceFile(partial, target, error);
}

/** Identifies the source a cached catalog came from, to skip work on the next start. */
QByteArray stampFor(const QFileInfo &source)
{
    return source.absoluteFilePath().toUtf8() + '\n' + QByteArray::number(source.lastModified().toMSecsSinceEpoch()) + '\n'
        + QByteArray::number(source.size()) + '\n';
}

bool isUpToDate(const QString &target, const QString &stampPath, const QByteArray &stamp)
{
    QFile file(stampPath);
    return QFileInfo(target).isFile() && file.open(QIODevice::ReadOnly) && file.readAll() == stamp;
}

void writeStamp(const QString &stampPath, const QByteArray &stamp)
{
    QFile file(stampPath);
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        file.write(stamp);
    }
}
} // namespace

bool TranslationCatalogResult::hasLanguage(const QString &code) const
{
    return std::any_of(languages.cbegin(), languages.cend(), [&code](const TranslationLanguage &language) {
        return language.code == code;
    });
}

QString TranslationCatalog::domain()
{
    return QStringLiteral("br-waypoint");
}

QStringList TranslationCatalog::defaultSearchDirs()
{
    const QString user = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/br-waypoint/locales");
    // The binary lives in <prefix>/bin, so the installed translations are in <prefix>/locales.
    const QString system = QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../locales"));
    return {user, system};
}

QString TranslationCatalog::defaultCacheDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/br-waypoint/locales");
}

bool TranslationCatalog::isValidLanguageCode(const QString &code)
{
    // ll, lll, ll_CC, with an optional @variant (e.g. sr@latin). Anything else,
    // including names with dots or slashes, is ignored.
    static const QRegularExpression pattern(QStringLiteral("^[a-z]{2,3}(_[A-Z]{2})?(@[a-z]+)?$"));
    return pattern.match(code).hasMatch();
}

QString TranslationCatalog::nativeName(const QString &code)
{
    if (code == QLatin1String("en")) {
        return QStringLiteral("English");
    }
    const QString localeName = code.section(QLatin1Char('@'), 0, 0);
    const QLocale locale(localeName);
    if (locale.language() == QLocale::C) {
        return code;
    }
    QString name = locale.nativeLanguageName();
    if (localeName.contains(QLatin1Char('_'))) {
        const QString territory = locale.nativeTerritoryName();
        if (!territory.isEmpty() && !name.contains(territory, Qt::CaseInsensitive)) {
            name = QStringLiteral("%1 (%2)").arg(name, territory);
        }
    }
    if (name.isEmpty()) {
        return code;
    }
    name[0] = name.at(0).toUpper();
    return name;
}

TranslationCatalogResult TranslationCatalog::prepare(const QStringList &searchDirs, const QString &cacheDir, const QString &domain, const QString &msgfmt)
{
    TranslationCatalogResult result;
    result.catalogDir = cacheDir;
    if (cacheDir.isEmpty() || !QDir().mkpath(cacheDir)) {
        result.problems.append({cacheDir, QStringLiteral("could not create the translation cache directory")});
        return result;
    }

    const QString moName = domain + QStringLiteral(".mo");
    const QString poName = domain + QStringLiteral(".po");
    QSet<QString> resolved;

    for (const QString &dirPath : searchDirs) {
        const QDir dir(dirPath);
        if (dirPath.isEmpty() || !dir.exists()) {
            continue;
        }
        const QStringList codes = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QString &code : codes) {
            if (resolved.contains(code) || !isValidLanguageCode(code)) {
                continue;
            }

            const QFileInfo po(dir.filePath(code + QLatin1Char('/') + poName));
            const QFileInfo mo(dir.filePath(code + QStringLiteral("/LC_MESSAGES/") + moName));
            const QString targetDir = cacheDir + QLatin1Char('/') + code + QStringLiteral("/LC_MESSAGES");
            const QString target = targetDir + QLatin1Char('/') + moName;
            const QString stampPath = cacheDir + QLatin1Char('/') + code + QStringLiteral("/source.stamp");

            // A .po wins when there is no .mo or when it is newer; the .mo is the fallback.
            QList<QFileInfo> candidates;
            if (po.isFile() && (!mo.isFile() || po.lastModified() > mo.lastModified())) {
                candidates.append(po);
            }
            if (mo.isFile()) {
                candidates.append(mo);
            }
            if (candidates.isEmpty() || !QDir().mkpath(targetDir)) {
                continue;
            }

            for (const QFileInfo &source : std::as_const(candidates)) {
                const QByteArray stamp = stampFor(source);
                bool ok = isUpToDate(target, stampPath, stamp);
                if (!ok) {
                    QString error;
                    const bool isPo = source.suffix() == QLatin1String("po");
                    ok = isPo ? compilePo(msgfmt, source.absoluteFilePath(), target, &error) : copyMo(source.absoluteFilePath(), target, &error);
                    if (ok) {
                        writeStamp(stampPath, stamp);
                    } else {
                        result.problems.append({source.absoluteFilePath(), error});
                    }
                }
                if (ok) {
                    resolved.insert(code);
                    result.languages.append({code, source.absoluteFilePath()});
                    break;
                }
            }
        }
    }

    // Drop cached catalogs whose source is gone or broken, so they leave the selector.
    const QDir cache(cacheDir);
    const QStringList cached = cache.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &code : cached) {
        if (!resolved.contains(code)) {
            QDir(cache.filePath(code)).removeRecursively();
        }
    }

    std::sort(result.languages.begin(), result.languages.end(), [](const TranslationLanguage &a, const TranslationLanguage &b) {
        return a.code < b.code;
    });
    return result;
}

} // namespace Waypoint
