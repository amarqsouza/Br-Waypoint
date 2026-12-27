#pragma once

#include "operations/gitfailure.h"
#include "operations/receiveflow.h"
#include "operations/remoteaddress.h"
#include "operations/sendflow.h"

#include <QString>

class KMessageWidget;

namespace Waypoint
{

/**
 * The messages of specs.md, seção 9: every message is translatable and
 * says what to do; git's own output stays available in "Detalhes".
 */
namespace FailureTexts
{
/// For a failed git command (record, correct, undo...).
QString forFailure(GitFailure failure);
/// Why an address typed by the user is not accepted (seção 7.2.3); empty when it is.
QString forAddress(const RemoteAddress &address);
/// Why the SSH form of an https:// address is better, on a computer with a key (seção 7.2.3).
QString sshFormHint(const QString &sshForm);

struct SendMessage {
    int type = 0; ///< KMessageWidget::MessageType
    QString text;
};
SendMessage forSendResult(const SendResult &result);
SendMessage forReceiveResult(const ReceiveResult &result);

/**
 * Shows @p text in @p widget, with a "Details" action when @p details is not
 * empty. Earlier actions of the widget are removed.
 */
void show(KMessageWidget *widget, int type, const QString &text, const QString &details = QString());
} // namespace FailureTexts

} // namespace Waypoint
