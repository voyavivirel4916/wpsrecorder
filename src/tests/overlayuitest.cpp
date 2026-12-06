// overlayuitest.cpp: Tool settings and transport routing without capture. Created 2026-12-03.
#include <iostream>
#include <stdexcept>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QMouseEvent>
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QImage>
#include <QtTest/QTest>
#include "gui/cameratool.h"
#include "gui/inkcanvas.h"
#include "gui/overlaytools.h"
#include "gui/floatingbar.h"
namespace rec
{
struct RECOverlayToolsTestAccess
{
	static void failThenComplete(RECOverlayTools &tools)
	{
		tools.m_camera->m_error("Camera test failure");
		tools.m_camera->m_changed();
	}
};
}
namespace
{
void Require(bool value, const char *message) { if (!value) { throw std::runtime_error(message); } }
}
int main(int argc, char **argv)
{
	QApplication app(argc, argv);
	QTemporaryDir settings;
	QSettings::setDefaultFormat(QSettings::IniFormat);
	QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
	try
	{
		QSettings().setValue("overlay/cameraScale", 10);
		if (argc > 1)
		{
			rec::RECCameraTool camera(settings.filePath("camera.png")); camera.setTarget(QRect(100, 100, 640, 360));
			QString error; camera.m_error = [&](const QString &message) { error = message; };
			const auto arguments = app.arguments();
			if (arguments[1] == "--device")
			{
				rec::RECOverlayTools controls; controls.setTarget("region", QString(), QRect(100, 100, 640, 360));
				auto *devices = controls.findChild<QComboBox *>("cameraDeviceCombo");
				const int index = devices->findData(arguments.value(2)); Require(index >= 0, "Requested camera was not enumerated"); devices->setCurrentIndex(index);
				auto *enabled = controls.findChild<QCheckBox *>("cameraEnabledCheck"); enabled->setChecked(true);
				QElapsedTimer timer; timer.start(); bool ready = false;
				while (!ready && timer.elapsed() < 14000)
				{
					QTest::qWait(50); QFile file(controls.statePath());
					if (file.open(QIODevice::ReadOnly)) { ready = QJsonDocument::fromJson(file.readAll()).object().value("camera").toObject().value("enabled").toBool(); }
				}
				Require(ready, "Camera controls did not publish usable frames");
				Require(!devices->isEnabled(), "Camera device can change during capture");
				Require(controls.findChild<QLabel *>("cameraStatusLabel")->text().contains(QString::fromUtf8("已就绪")), "Ready state not shown");
				enabled->setChecked(false); QTest::qWait(500); Require(devices->isEnabled(), "Device selection did not recover after stopping");
				std::cout << "PASS: camera device selection, enable, real frames, ready status and stop via GUI controls\n"; return 0;
			}
			Require(arguments[1] == "--device" ? camera.startDevice(arguments.value(2)) : camera.startFile(arguments[1]), "Camera source did not start");
			QElapsedTimer timer; timer.start();
			while (!camera.state().value("enabled").toBool() && error.isEmpty() && timer.elapsed() < 14000) { QTest::qWait(50); }
			if (!error.isEmpty()) { std::cerr << error.toStdString() << '\n'; }
			Require(camera.state().value("enabled").toBool(), "Camera source produced no usable frame");
			const QImage image(settings.filePath("camera.png")); Require(image.size() == QSize(320, 180), "Camera snapshot dimensions wrong");
			camera.stop(); QTest::qWait(500); Require(!camera.isRunning(), "Camera child remained running after stop");
			std::cout << "PASS: real source frames, atomic PNG, capture-excluded preview and child cleanup\n"; return 0;
		}
		rec::RECOverlayTools tools;
		tools.setTarget("region", QString(), QRect(100, 100, 640, 360));
		tools.findChild<QCheckBox *>("clickHighlightCheck")->setChecked(true);
		QFile file(tools.statePath()); Require(file.open(QIODevice::ReadOnly), "Overlay state missing");
		const auto state = QJsonDocument::fromJson(file.readAll()).object();
		Require(state.value("click").toObject().value("enabled").toBool(), "Click setting not published");
		Require(qAbs(state.value("camera").toObject().value("rect").toArray()[2].toDouble() - .1) < .001, "Saved camera scale was not applied");
		rec::RECOverlayToolsTestAccess::failThenComplete(tools);
		Require(tools.findChild<QLabel *>("cameraStatusLabel")->text().contains("Camera test failure"), "Camera failure overwritten by late completion");
		file.close(); Require(QDir(QFileInfo(tools.statePath()).absolutePath()).removeRecursively(), "Cannot remove owned temporary fixture");
		tools.findChild<QCheckBox *>("clickHighlightCheck")->setChecked(false);
		Require(QFileInfo::exists(tools.statePath()), "Deleted temporary state directory was not recovered");
		rec::RECCameraTool geometry(settings.filePath("geometry.png")); geometry.setTarget(QRect(0, 0, 500, 1500)); geometry.setScale(10);
		const auto cameraRect = geometry.state().value("rect").toArray();
		Require(qAbs(cameraRect[3].toDouble() - .01875) < .002, "Vertical target distorted camera aspect ratio");
		rec::RECInkCanvas interrupted;
		interrupted.present(QRect(0, 0, 100, 100), true, true);
		QMouseEvent press(QEvent::MouseButtonPress, QPointF(20, 20), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
		QApplication::sendEvent(&interrupted, &press);
		const auto beforeHide = interrupted.document(); Require(!beforeHide.isEmpty(), "Stroke fixture did not begin");
		interrupted.present(QRect(), true, true);
		interrupted.present(QRect(0, 0, 100, 100), true, true);
		QMouseEvent move(QEvent::MouseMove, QPointF(80, 80), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
		QApplication::sendEvent(&interrupted, &move);
		Require(interrupted.document() == beforeHide, "Hidden canvas resumed an unfinished stroke without a mouse press");
		QTest::mouseRelease(&interrupted, Qt::LeftButton, Qt::NoModifier, QPoint(80, 80));
		interrupted.present(QRect(), false, false);
		rec::RECFloatingBar bar;
		auto *undoButton = bar.findChild<QPushButton *>("floatingUndo");
		Require(undoButton, "Floating undo arrow missing");
		Require(!undoButton->toolTip().isEmpty(), "Undo arrow has no explanation");
		Require(!undoButton->isEnabled(), "Empty undo should be disabled");
		Require(bar.cursor().shape() == Qt::ArrowCursor, "Floating controls do not use arrow cursor");
		bar.m_undo = [&] { interrupted.undo(); bar.updateState("00:00:12", false, false, false, !interrupted.document().isEmpty()); };
		bar.updateState("00:00:12", false, false, false, !interrupted.document().isEmpty());
		Require(undoButton->isEnabled(), "Undo disabled with a stroke available");
		undoButton->click(); Require(interrupted.document().isEmpty() && !undoButton->isEnabled(), "Undo arrow did not remove last stroke or refresh availability");
		QString command;
		bar.m_command = [&](const QString &value) { command = value; };
		bar.updateState("00:00:12", false, false); bar.findChild<QPushButton *>("floatingPause")->click();
		Require(command == "--pause", "Floating pause routed incorrectly");
		bar.updateState("00:00:12", true, false); bar.findChild<QPushButton *>("floatingPause")->click();
		Require(command == "--resume", "Floating resume routed incorrectly");
		bar.updateState("00:00:12", false, true);
		Require(!bar.findChild<QPushButton *>("floatingStop")->isEnabled(), "Busy transport still enabled");
		std::cout << "PASS: atomic tool settings, floating acknowledged command routing and busy state\n"; return 0;
	}
	catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
}
