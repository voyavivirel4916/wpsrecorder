// capturefixture.cpp: Isolated colored target for crop/resize/close tests. Created 2026-12-02.
#include <QApplication>
#include <QPainter>
#include <QTimer>
#include <QWidget>
class RECCaptureFixture : public QWidget
{
protected:
	virtual void paintEvent(QPaintEvent *) override
	{
		QPainter painter(this);
		painter.fillRect(QRect(0, 0, width() / 2, height()), QColor(240, 20, 20));
		painter.fillRect(QRect(width() / 2, 0, width() - width() / 2, height()), QColor(20, 220, 40));
	}
};
int main(int argc, char **argv)
{
	QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
	QApplication app(argc, argv);
	RECCaptureFixture window;
	// Region capture observes the desktop, so keep the known color fixture unobscured.
	window.setWindowFlag(Qt::WindowStaysOnTopHint);
	window.setWindowTitle("Recorder capture fixture");
	window.setGeometry(100, 100, 640, 360);
	window.show();
	const bool dynamic = app.arguments().contains("--dynamic");
	const bool minimize = app.arguments().contains("--minimize");
	if (dynamic)
	{
		QTimer::singleShot(1300, &window, [&window] { window.move(420, 180); });
		QTimer::singleShot(2600, &window, [&window] { window.resize(820, 460); });
		QTimer::singleShot(3400, &window, [&window] { window.resize(560, 320); });
		QTimer::singleShot(4000, &window, [&window] { window.resize(820, 460); });
		QTimer::singleShot(5200, &window, [&window, minimize] { if (minimize) { window.showMinimized(); } else { window.close(); } });
		QTimer::singleShot(10000, &app, &QApplication::quit);
	}
	return app.exec();
}
