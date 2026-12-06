#ifndef REC_CAPTURE_TOOLS_H
#define REC_CAPTURE_TOOLS_H
#include <QJsonObject>
#include "core/types.h"
namespace rec
{
QJsonObject ListWindows();
QJsonObject Screenshot(const RECConfig &config);
}
#endif
