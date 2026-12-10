#include "gitenvironment.h"

#include <QSet>
#include <QStandardPaths>

namespace Waypoint
{

namespace
{
QString askPassProgram()
{
    static const QString program = [] {
        const QString found = QStandardPaths::findExecutable(QStringLiteral("ksshaskpass"));
        return found.isEmpty() ? QStringLiteral("ksshaskpass") : found;
    }();
    return program;
}

bool isUnsafeInheritedVariable(const QString &name)
{
    // Variables that redirect git to another repository or inject configuration.
    static const QSet<QString> names{
        QStringLiteral("GIT_DIR"),
        QStringLiteral("GIT_WORK_TREE"),
        QStringLiteral("GIT_INDEX_FILE"),
        QStringLiteral("GIT_OBJECT_DIRECTORY"),
        QStringLiteral("GIT_ALTERNATE_OBJECT_DIRECTORIES"),
        QStringLiteral("GIT_COMMON_DIR"),
        QStringLiteral("GIT_NAMESPACE"),
        QStringLiteral("GIT_PREFIX"),
        QStringLiteral("GIT_QUARANTINE_PATH"),
        QStringLiteral("GIT_CONFIG_PARAMETERS"),
        QStringLiteral("GIT_CONFIG_COUNT"),
        QStringLiteral("GIT_EXTERNAL_DIFF"),
        QStringLiteral("GIT_DIFF_OPTS"),
    };
    return names.contains(name) || name.startsWith(QLatin1String("GIT_CONFIG_KEY_")) || name.startsWith(QLatin1String("GIT_CONFIG_VALUE_"));
}
} // namespace

QProcessEnvironment gitEnvironment(const QProcessEnvironment &base, bool automatic)
{
    QProcessEnvironment environment = base;
    const QStringList keys = environment.keys();
    for (const QString &key : keys) {
        if (isUnsafeInheritedVariable(key)) {
            environment.remove(key);
        }
    }

    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    // LANGUAGE would translate git's messages even with LC_ALL set (the app
    // sets it for the language chosen by the user).
    environment.remove(QStringLiteral("LANGUAGE"));
    environment.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));
    environment.insert(QStringLiteral("GIT_ASKPASS"), askPassProgram());
    environment.insert(QStringLiteral("SSH_ASKPASS"), askPassProgram());
    environment.insert(QStringLiteral("SSH_ASKPASS_REQUIRE"), QStringLiteral("prefer"));
    // Safety net: messages go through standard input (-F -) and merges use
    // --no-edit; ":" is git's own "do not launch an editor".
    environment.insert(QStringLiteral("GIT_EDITOR"), QStringLiteral(":"));
    environment.insert(QStringLiteral("GIT_SEQUENCE_EDITOR"), QStringLiteral(":"));
    environment.insert(QStringLiteral("GIT_MERGE_AUTOEDIT"), QStringLiteral("no"));

    if (automatic) {
        environment.insert(QStringLiteral("GIT_OPTIONAL_LOCKS"), QStringLiteral("0"));
    } else {
        environment.remove(QStringLiteral("GIT_OPTIONAL_LOCKS"));
    }
    return environment;
}

QStringList filterQueryArguments()
{
    return {QStringLiteral("config"), QStringLiteral("--null"), QStringLiteral("--show-scope"), QStringLiteral("--get-regexp"), QStringLiteral("^filter\\.")};
}

QStringList repositoryFilterNames(const QByteArray &configOutput)
{
    // Records: <scope> NUL <key> LF <value> NUL
    QStringList names;
    const QList<QByteArray> fields = configOutput.split('\0');
    for (qsizetype i = 0; i + 1 < fields.size(); i += 2) {
        const QByteArray &scope = fields.at(i);
        if (scope != "local" && scope != "worktree" && scope != "command") {
            continue;
        }
        const QByteArray &keyAndValue = fields.at(i + 1);
        const qsizetype newline = keyAndValue.indexOf('\n');
        const QByteArray key = newline >= 0 ? keyAndValue.left(newline) : keyAndValue;
        // filter.<name>.<variable>; the name itself may contain dots.
        if (!key.startsWith("filter.")) {
            continue;
        }
        const qsizetype lastDot = key.lastIndexOf('.');
        if (lastDot <= 7) {
            continue;
        }
        const QString name = QString::fromUtf8(key.mid(7, lastDot - 7));
        if (!names.contains(name)) {
            names.append(name);
        }
    }
    return names;
}

QStringList filterNeutralizingOptions(const QStringList &filterNames)
{
    QStringList options;
    for (const QString &name : filterNames) {
        options << QStringLiteral("-c") << QStringLiteral("filter.%1.clean=").arg(name);
        options << QStringLiteral("-c") << QStringLiteral("filter.%1.smudge=").arg(name);
        options << QStringLiteral("-c") << QStringLiteral("filter.%1.process=").arg(name);
        options << QStringLiteral("-c") << QStringLiteral("filter.%1.required=false").arg(name);
    }
    return options;
}

} // namespace Waypoint
