// uiwords.cpp: Load UI words from the deployment resource. Created 2026-12-03.
#include "uiwords.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
namespace rec
{
void ConfigureMediaBackend()
{
	// Qt caches provider preferences at first multimedia use, including camera enumeration.
	if (qEnvironmentVariableIsEmpty("QT_MULTIMEDIA_PREFERRED_PLUGINS"))
	{
		qputenv("QT_MULTIMEDIA_PREFERRED_PLUGINS", "windowsmediafoundation");
	}
}
QString UiText(const char *key)
{
	static const QJsonObject texts = []
	{
		QFile file(QCoreApplication::applicationDirPath() + "/ui_zh_CN.json");
		if (!file.open(QIODevice::ReadOnly)) { return QJsonObject{}; }
		return QJsonDocument::fromJson(file.readAll()).object();
	}();
	return texts.value(key).toString(QString::fromLatin1(key));
}
}
