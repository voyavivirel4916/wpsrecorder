// service.h: User-session local recording service. Created 2026-12-02.
#ifndef REC_SERVICE_H
#define REC_SERVICE_H
#include <QJsonObject>
#include <QString>
#include "core/types.h"
namespace rec
{
int RunWorker(const RECConfig &config, const QString &token);
QJsonObject StartRemote(const RECConfig &config, bool wait);
QJsonObject RemoteCommand(const QString &command);
QJsonObject RemoteSessionCommand(const QString &command, const QString &expectedToken);
}
#endif
