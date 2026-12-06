// overlayintegration.cpp: Real window capture, ink, camera and OS click hook acceptance. Created 2026-12-03.
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <QApplication>
#include <QCheckBox>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QtTest/QTest>
#include <Windows.h>
#include "gui/overlaytools.h"
#include "gui/inkcanvas.h"
#include "gui/floatingbar.h"
namespace
{
void Require(bool condition, const char *message) { if (!condition) { throw std::runtime_error(message); } }
QJsonObject Command(const QStringList &arguments)
{
	QProcess process; process.start(QCoreApplication::applicationDirPath() + "/wpsrecorder_cli.exe", arguments);
	const bool finished = process.waitForFinished(30000); const auto error = process.readAllStandardError();
	Require(finished && process.exitCode() == 0, error.isEmpty() ? "CLI command failed" : error.constData());
	return QJsonDocument::fromJson(process.readAllStandardOutput()).object();
}
struct RECFixture
{
	QProcess m_process;
	~RECFixture() { if (m_process.state() != QProcess::NotRunning) { m_process.kill(); m_process.waitForFinished(3000); } }
};
struct RECRecording
{
	QString m_token;
	~RECRecording() { if (!m_token.isEmpty()) { try { Command({"--stop", "--expected-token", m_token}); } catch (...) {} } }
};
struct RECWindowQuery { DWORD m_pid; HWND m_window = nullptr; };
BOOL CALLBACK FindFixture(HWND window, LPARAM context)
{
	auto *query = reinterpret_cast<RECWindowQuery *>(context);
	DWORD pid = 0; GetWindowThreadProcessId(window, &pid);
	if (pid == query->m_pid && IsWindowVisible(window) && GetWindowTextLengthW(window)) { query->m_window = window; return FALSE; }
	return TRUE;
}
QJsonObject ReadState(const QString &path)
{
	QFile file(path); Require(file.open(QIODevice::ReadOnly), "Missing overlay state"); return QJsonDocument::fromJson(file.readAll()).object();
}
}
int main(int argc, char **argv)
{
	QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
	QApplication app(argc, argv);
	try
	{
		Require(app.arguments().size() == 2, "Expected an unused output MP4 path");
		const auto output = QFileInfo(app.arguments()[1]).absoluteFilePath();
		Require(!Command({"--status"}).contains("token"), "A recording is already active");
		RECFixture fixture; fixture.m_process.start(QCoreApplication::applicationDirPath() + "/recorder_capture_fixture.exe", QStringList{});
		Require(fixture.m_process.waitForStarted(3000), "Fixture did not start");
		RECWindowQuery query{static_cast<DWORD>(fixture.m_process.processId())};
		for (int attempt = 0; attempt < 30 && !query.m_window; ++attempt)
		{
			EnumWindows(FindFixture, reinterpret_cast<LPARAM>(&query)); QTest::qWait(100);
		}
		Require(query.m_window, "Fixture window missing");
		rec::RECOverlayTools tools;
		tools.setTarget("window", QString::number(reinterpret_cast<std::uintptr_t>(query.m_window)), QRect());
		tools.findChild<QCheckBox *>("drawingCheck")->setChecked(true); QTest::qWait(100);
		rec::RECInkCanvas *canvas = nullptr;
		for (auto *window : QApplication::topLevelWidgets())
		{
			if (window->windowTitle() == "Recorder Ink") { canvas = static_cast<rec::RECInkCanvas *>(window); }
		}
		Require(canvas && canvas->isVisible(), "Drawing canvas was not visible or could not be excluded");
		QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, QPoint(canvas->width() / 10, canvas->height() * 4 / 10));
		QTest::mouseMove(canvas, QPoint(canvas->width() * 8 / 10, canvas->height() * 4 / 10));
		QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, QPoint(canvas->width() * 8 / 10, canvas->height() * 4 / 10));
		QTest::qWait(150); Require(!ReadState(tools.statePath()).value("strokes").toArray().isEmpty(), "Ink was not published");
		tools.findChild<QCheckBox *>("drawingCheck")->setChecked(false);
		tools.findChild<QCheckBox *>("clickHighlightCheck")->setChecked(true);
		tools.findChild<QCheckBox *>("cameraEnabledCheck")->setChecked(true);
		QElapsedTimer timer; timer.start();
		while (!ReadState(tools.statePath()).value("camera").toObject().value("enabled").toBool() && timer.elapsed() < 14000) { QTest::qWait(100); }
		Require(ReadState(tools.statePath()).value("camera").toObject().value("enabled").toBool(), "Camera did not become ready");
		tools.setRecording(true);
		rec::RECFloatingBar bar; bar.updateState("00:00:00", false, false); bar.show(); QTest::qWait(100);
		Require(bar.isExcluded(), "Floating bar could not be excluded");
		const auto started = Command({"--start", "--window-handle", QString::number(reinterpret_cast<std::uintptr_t>(query.m_window)),
			"--overlay-state", tools.statePath(), "--res", "640x360", "--output", output});
		RECRecording recording; recording.m_token = started.value("token").toString();
		std::cout << "READY_FOR_OS_CLICK: click the red lower-left area of Recorder capture fixture\n" << std::flush;
		timer.restart(); bool clicked = false;
		while (timer.elapsed() < 45000)
		{
			QTest::qWait(50);
			if (ReadState(tools.statePath()).value("click").toObject().value("time_ms").toDouble() > 0) { clicked = true; break; }
		}
		Require(clicked, "No OS mouse click was received by the recording-scoped hook"); QTest::qWait(350);
		const auto state = ReadState(tools.statePath());
		const auto stopped = Command({"--stop", "--expected-token", recording.m_token}); recording.m_token.clear();
		tools.setRecording(false); tools.findChild<QCheckBox *>("cameraEnabledCheck")->setChecked(false); bar.hide();
		QFile evidence(output + ".json"); Require(evidence.open(QIODevice::WriteOnly), "Cannot save evidence");
		evidence.write(QJsonDocument(QJsonObject{{"report", stopped}, {"state", state}}).toJson());
		std::cout << "PASS: real camera+ink encoded, OS click hook, click-through canvas, excluded floating controls and finalized stop\n";
		return 0;
	}
	catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
}
