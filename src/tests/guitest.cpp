// guitest.cpp: Offscreen settings and countdown state test, no desktop capture. Created 2026-12-02.
#include <iostream>
#include <stdexcept>
#include <QApplication>
#include <QComboBox>
#include <QTabWidget>
#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QtTest/QTest>
#include "gui/mainwindow.h"
#include "gui/regionselector.h"

namespace
{
void Require(bool condition, const char *message) { if (!condition) { throw std::runtime_error(message); } }
}
int main(int argc, char **argv)
{
	QApplication app(argc, argv);
	QTemporaryDir directory;
	QSettings::setDefaultFormat(QSettings::IniFormat);
	QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
	QCoreApplication::setOrganizationName("RecorderGuiTest");
	QCoreApplication::setApplicationName("IsolatedPreferences");
	try
	{
		const QRect monitor(-1920, 0, 1920, 1080);
		Require(rec::MapPhysicalRegion(QRect(100, 50, 200, 100), QSize(1280, 720), monitor) == QRect(-1770, 75, 300, 150), "150% DPI or negative origin mapping failed");
		Require(rec::MapPhysicalRegion(QRect(0, 0, 1280, 720), QSize(1280, 720), monitor) == monitor, "Full-monitor mapping failed");
		Require(rec::MapPhysicalRegion(QRect(1, 1, 1, 1), QSize(1536, 864), QRect(0, 0, 1920, 1080)) == QRect(1, 1, 2, 2), "Fractional DPI boundary mapping failed");
		Require(rec::MapPhysicalRegion(QRect(-10, -10, 20, 20), QSize(1280, 720), monitor) == QRect(-1920, 0, 15, 15), "Clipped selection mapping failed");
		{
			rec::RECMainWindow window;
			window.show();
			auto *fps = window.findChild<QSpinBox *>("fpsSpin");
			auto *resolution = window.findChild<QComboBox *>("resolutionCombo");
			auto *countdown = window.findChild<QComboBox *>("countdownCombo");
			auto *start = window.findChild<QPushButton *>("recordButton");
			auto *stop = window.findChild<QPushButton *>("stopButton");
			Require(fps && resolution && countdown && start && stop, "Controls missing");
			auto *cameraEntry = window.findChild<QPushButton *>("cameraToolsButton");
			auto *inkEntry = window.findChild<QPushButton *>("annotationToolsButton");
			Require(cameraEntry && inkEntry, "Camera and annotation entries missing");
			QTest::mouseClick(cameraEntry, Qt::LeftButton);
			QWidget *tools = nullptr;
			for (auto *widget : QApplication::topLevelWidgets()) { if (widget->objectName() == "overlayTools") { tools = widget; } }
			Require(tools && tools->isVisible(), "Camera entry did not open tools");
			auto *tabs = tools->findChild<QTabWidget *>("lectureTabs");
			Require(tabs && tabs->currentWidget()->objectName() == "cameraPage", "Camera entry opened the wrong page");
			Require(!tools->findChild<QCheckBox *>("cameraEnabledCheck")->isChecked(), "Opening camera page unexpectedly enabled device");
			QTest::mouseClick(inkEntry, Qt::LeftButton);
			Require(tabs->currentWidget()->objectName() == "annotationPage", "Annotation entry opened the wrong page");
			tools->hide();
			auto *reset = window.findChild<QPushButton *>("resetTimerButton");
			Require(reset && reset->isEnabled(), "Idle timer reset button missing");
			auto *clock = window.findChild<QLabel *>("clockLabel");
			auto *fileLabel = window.findChild<QLabel *>("fileLabel");
			const auto previousFile = fileLabel->text();
			clock->setText("00:00:34"); window.findChild<QLabel *>("metricsLabel")->setText("30 FPS");
			QTest::mouseClick(reset, Qt::LeftButton);
			Require(clock->text() == "00:00:00" && window.findChild<QLabel *>("metricsLabel")->text().isEmpty(), "Timer reset left stale recording display");
			Require(fileLabel->text() == previousFile, "Timer reset removed the saved file reference");
			for (auto *label : window.findChildren<QLabel *>()) { Require(label->text() != QString::fromUtf8("录下画面，也留下清晰的讲解。"), "Removed tagline still visible"); }
			fps->setValue(24);
			resolution->setCurrentIndex(2);
			countdown->setCurrentIndex(2);
			window.findChild<QLineEdit *>("directoryEdit")->setText(directory.path());
			QTest::mouseClick(start, Qt::LeftButton);
			Require(!reset->isEnabled(), "Timer reset enabled during countdown");
			Require(!fps->isEnabled() && !start->isEnabled() && stop->isEnabled(), "Countdown control state incorrect");
			Require(window.findChild<QLabel *>("clockLabel")->text() == "5", "Five-second countdown did not start");
			QTest::qWait(50);
			QTest::mouseClick(stop, Qt::LeftButton);
			Require(fps->isEnabled() && start->isEnabled() && !stop->isEnabled(), "Countdown cancellation failed");
			Require(window.findChild<QLabel *>("clockLabel")->text() == "00:00:00", "Countdown clock did not reset");
			window.close();
		}
		{
			rec::RECMainWindow window;
			Require(window.findChild<QSpinBox *>("fpsSpin")->value() == 24, "FPS setting was lost");
			Require(window.findChild<QComboBox *>("resolutionCombo")->currentIndex() == 2, "Resolution setting was lost");
			Require(window.findChild<QComboBox *>("countdownCombo")->currentIndex() == 2, "Countdown setting was lost");
			Require(window.findChild<QLineEdit *>("directoryEdit")->text() == directory.path(), "Directory setting was lost");
			window.close();
		}
		std::cout << "PASS: countdown state, cancellation, settings persisted across windows; no capture\n";
		{
			rec::RECMainWindow window(directory.path() + "/missing-cli.exe");
			window.show();
			window.findChild<QComboBox *>("countdownCombo")->setCurrentIndex(1);
			auto *start = window.findChild<QPushButton *>("recordButton");
			QTest::mouseClick(start, Qt::LeftButton);
			Require(!window.findChild<QPushButton *>("audioCheckButton")->isEnabled(), "Diagnostics enabled during countdown");
			QTest::qWait(3300);
			Require(start->isEnabled(), "Missing CLI left UI disabled after countdown");
			Require(window.findChild<QLabel *>("messageLabel")->text().contains("wpsrecorder_cli.exe"), "Missing CLI error not visible");
			window.close();
		}
		return 0;
	}
	catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
}
