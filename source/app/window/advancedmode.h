#pragma once

#include <QObject>
#include <QString>

namespace Waypoint
{

/**
 * "Modo avançado" (specs.md, seção 6.4): a switch on the toolbar, saved in
 * the settings. When on, the staging area is explicit, Git's own terms show
 * next to the app's, and the dialogs offer extra options such as rebase.
 */
class AdvancedMode : public QObject
{
    Q_OBJECT

public:
    static AdvancedMode *instance();

    bool isOn() const;
    void setOn(bool on);

    /**
     * @p text followed by Git's own term, "Enviar (push)", in the advanced
     * mode; @p text alone otherwise, or when it already is the term.
     */
    static QString withGitTerm(const QString &text, const QString &term);

Q_SIGNALS:
    void changed(bool on);

private:
    explicit AdvancedMode(QObject *parent = nullptr);
    bool m_on = false;
};

} // namespace Waypoint
