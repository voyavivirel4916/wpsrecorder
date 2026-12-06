// inkinteractiontest.cpp: Native popup persistence and layered-window mouse hit testing.
#include <iostream>
#include <QApplication>
#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QToolButton>
#include <QScreen>
#include <QTimer>
#include <QElapsedTimer>
#include <QProcess>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPushButton>
#include <QLabel>
#include "gui/floatingbar.h"
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest/QTest>
#include <Windows.h>
#include "gui/overlaytools.h"
#include "gui/inkcanvas.h"
#include "gui/regionselector.h"
namespace
{
QJsonObject Command(const QStringList &arguments)
{
	QProcess process; process.start(QCoreApplication::applicationDirPath() + "/wpsrecorder_cli.exe", arguments);
	if (!process.waitForFinished(30000) || process.exitCode() != 0) { throw std::runtime_error(process.readAllStandardError().constData()); }
	return QJsonDocument::fromJson(process.readAllStandardOutput()).object();
}
struct RECSessionGuard
{
	QString m_token;
	~RECSessionGuard() { if (!m_token.isEmpty()) { try { Command({"--stop", "--expected-token", m_token}); } catch (...) {} } }
};
int RecordInk(const QString &output)
{
	if (Command({"--status"}).contains("token")) { throw std::runtime_error("Another recording is active"); }
	QWidget fixture; fixture.setWindowTitle("Recorder ink acceptance"); fixture.resize(700, 420); fixture.move(80, 130);
	fixture.setStyleSheet("background:#163541;color:white;");
	auto *label = new QLabel("Draw a yellow stroke inside this isolated recording target", &fixture); label->move(20, 30);
	fixture.show(); QTest::qWait(300);
	rec::RECOverlayTools tools; tools.setTarget("window", QString::number(fixture.winId()), QRect());
	rec::RECFloatingBar bar; bar.move(100, 20); bar.show(); tools.setFloatingControls(&bar); tools.m_raiseControls = [&] { bar.raise(); };
	bar.m_annotate = [&] { tools.toggleDrawing(); bar.updateState("00:00:00", false, false, tools.isDrawing()); };
	RECSessionGuard session;
	const auto started = Command({"--start", "--window-handle", QString::number(fixture.winId()), "--overlay-state", tools.statePath(), "--res", "640x360", "--output", output});
	session.m_token = started.value("token").toString(); tools.setRecording(true);
	bar.findChild<QPushButton *>("floatingDraw")->click(); tools.move(950, 120);
	if (!tools.isDrawing()) { throw std::runtime_error("Floating annotation entry did not enable drawing"); }
	std::cout << "READY_FOR_OS_DRAG: drag inside Recorder ink acceptance\n" << std::flush;
	QElapsedTimer timer; timer.start(); QJsonObject state; bool drawn = false;
	while (!drawn && timer.elapsed() < 90000)
	{
		QTest::qWait(50); QFile file(tools.statePath());
		if (file.open(QIODevice::ReadOnly)) { state = QJsonDocument::fromJson(file.readAll()).object(); drawn = !state.value("strokes").toArray().isEmpty(); }
	}
	if (!drawn) { throw std::runtime_error("No native drawing stroke received"); }
	QTest::qWait(1500); tools.findChild<QPushButton *>("finishDrawingButton")->click();
	if (tools.isDrawing()) { throw std::runtime_error("Finish drawing did not restore input mode"); }
	QTest::qWait(1500);
	const auto stopped = Command({"--stop", "--expected-token", session.m_token}); session.m_token.clear(); tools.setRecording(false);
	QFile evidence(output + ".json"); if (!evidence.open(QIODevice::WriteOnly)) { throw std::runtime_error("Cannot save acceptance report"); }
	evidence.write(QJsonDocument(QJsonObject{{"report", stopped}, {"overlay", state}}).toJson());
	std::cout << "PASS: floating entry, actual OS drawing while recording, finish drawing, preserved ink and finalized video\n";
	return 0;
}
}
int main(int argc, char **argv)
{
	QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
	QApplication app(argc, argv);
	QTemporaryDir directory;
	QSettings::setDefaultFormat(QSettings::IniFormat);
	QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
	app.setOrganizationName("RecorderInteractionTest"); app.setApplicationName("Isolated");
	if (app.arguments().size() == 3 && app.arguments()[1] == "--record-output")
	{
		try { return RecordInk(app.arguments()[2]); }
		catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
	}
	rec::RECFloatingBar bar; bar.show(); QTimer refresh;
	QObject::connect(&refresh, &QTimer::timeout, [&] { bar.updateState("00:00:01", false, false); bar.raise(); }); refresh.start(500);
	rec::RECOverlayTools tools; tools.setFloatingControls(&bar); tools.m_raiseControls = [&] { bar.raise(); }; tools.setRecording(true);
	bar.m_annotate = [&] { tools.toggleDrawing(); };
	bar.findChild<QPushButton *>("floatingDraw")->click();
	const bool oneClick = tools.isDrawing() && !tools.isVisible();
	tools.openAnnotations(); QTest::qWait(300);
	auto *arrow = tools.findChild<QToolButton *>("inkTool_arrow");
	const bool directTools = arrow && tools.findChild<QToolButton *>("inkTool_pen") && tools.findChild<QToolButton *>("inkTool_highlighter")
		&& tools.findChild<QToolButton *>("inkTool_eraser") && tools.findChild<QToolButton *>("inkTool_rectangle");
	if (arrow) { QTest::mouseClick(arrow, Qt::LeftButton); } QTest::qWait(1300);
	const bool popup = directTools && arrow->isChecked();
	tools.findChild<QCheckBox *>("drawingCheck")->setChecked(true); tools.move(app.primaryScreen()->geometry().right() - tools.width(), 20); QTest::qWait(300);
	rec::RECInkCanvas *canvas = nullptr;
	for (auto *widget : app.topLevelWidgets())
	{
		if (widget->windowTitle() == "Recorder Ink") { canvas = static_cast<rec::RECInkCanvas *>(widget); }
	}
	const auto physical = rec::PhysicalScreenBounds(app.primaryScreen());
	const POINT point{physical.x() + physical.width() / 3, physical.y() + physical.height() / 3};
	const auto hit = WindowFromPoint(point);
	RECT canvasRect{}; if (canvas) { GetWindowRect(reinterpret_cast<HWND>(canvas->winId()), &canvasRect); }
	std::cout << "canvas=" << (canvas ? canvas->winId() : 0) << " hit=" << reinterpret_cast<std::uintptr_t>(hit)
		<< " nativeVisible=" << (canvas && IsWindowVisible(reinterpret_cast<HWND>(canvas->winId()))) << " alpha=" << (canvas ? canvas->grab().toImage().pixelColor(canvas->width()/3,canvas->height()/3).alpha() : -1) << " visible=" << (canvas && canvas->isVisible()) << " point=" << point.x << ',' << point.y
		<< " bounds=" << canvasRect.left << ',' << canvasRect.top << ',' << canvasRect.right << ',' << canvasRect.bottom
		<< " exstyle=" << (canvas ? GetWindowLongPtrW(reinterpret_cast<HWND>(canvas->winId()), GWL_EXSTYLE) : 0) << '\n';
	const bool receivesMouse = canvas && GetAncestor(hit, GA_ROOT) == reinterpret_cast<HWND>(canvas->winId());
	if (canvas) { canvas->raise(); } QTest::qWait(100);
	const auto buttonCenter = bar.findChild<QPushButton *>("floatingDraw")->mapToGlobal(bar.findChild<QPushButton *>("floatingDraw")->rect().center());
	const auto logical = app.primaryScreen()->geometry();
	const POINT controlPoint{physical.x() + (buttonCenter.x() - logical.x()) * physical.width() / logical.width(),
		physical.y() + (buttonCenter.y() - logical.y()) * physical.height() / logical.height()};
	const bool toolbarAccessible = GetAncestor(WindowFromPoint(controlPoint), GA_ROOT) == reinterpret_cast<HWND>(bar.winId());
	tools.setRecording(false); const bool stoppedDrawing = !tools.isDrawing();
	tools.findChild<QCheckBox *>("drawingCheck")->setChecked(false);
	std::cout << "popup_stays_open=" << popup << " empty_canvas_receives_mouse=" << receivesMouse << " one_click=" << oneClick << " toolbar_accessible=" << toolbarAccessible << " stop_restores_input=" << stoppedDrawing << '\n';
	return popup && receivesMouse && stoppedDrawing && oneClick && toolbarAccessible ? 0 : 1;
}
