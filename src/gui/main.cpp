// main.cpp: Native Qt desktop entry. Created 2026-12-02.
#include <QApplication>
#include <QFont>
#include <QIcon>
#include "mainwindow.h"
#include "uiwords.h"
int main(int argc, char **argv)
{
	rec::ConfigureMediaBackend();
	QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
	QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
	QApplication app(argc, argv);
	QCoreApplication::setOrganizationName("WpsRecorderCourse");
	QCoreApplication::setApplicationName("wpsrecorder");
	QCoreApplication::setApplicationVersion(REC_VERSION);
	app.setFont(QFont("Microsoft YaHei UI", 10));
	rec::RECMainWindow window;
	window.show();
	return app.exec();
}
