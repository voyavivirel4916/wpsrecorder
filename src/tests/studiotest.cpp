// studiotest.cpp: Editing state and cancellation without desktop capture. Created 2026-12-03.
#include <iostream>
#include <stdexcept>
#include <QApplication>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QFile>
#include <QEventLoop>
#include <QTimer>
#include <QMediaPlayer>
#include "gui/overlaytools.h"
#include <memory>
#include <QElapsedTimer>
#include <QComboBox>
#include <QSlider>
#include <QtTest/QTest>
#include "gui/studiowindow.h"
#include "media/exportjob.h"
namespace
{
void Require(bool value, const char *message) { if (!value) { throw std::runtime_error(message); } }
}
int main(int argc, char **argv)
{
	QApplication app(argc, argv);
	try
	{
		QTemporaryDir directory;
		const auto source = directory.filePath("source.mp4");
		QFile file(source); Require(file.open(QIODevice::WriteOnly), "Cannot create fixture"); file.write("fixture"); file.close();
		const bool afterCamera = app.arguments().contains("--after-camera");
		std::unique_ptr<rec::RECOverlayTools> captureTools;
		if (afterCamera) { captureTools = std::make_unique<rec::RECOverlayTools>(); }
		rec::RECStudioWindow studio;
		if (argc == 2 || afterCamera)
		{
			studio.show(); studio.openFile(app.arguments().last());
			QElapsedTimer loading; loading.start();
			while ((studio.findChild<QMediaPlayer *>()->duration() == 0 || studio.findChild<QMediaPlayer *>()->position() <= 0 || !studio.findChild<QMediaPlayer *>()->isVideoAvailable()) && studio.findChild<QMediaPlayer *>()->error() == QMediaPlayer::NoError && loading.elapsed() < 15000) { QTest::qWait(100); }
			QTest::qWait(1000);
			auto *player = studio.findChild<QMediaPlayer *>();
			std::cerr << "playback error=" << player->error() << " message=" << player->errorString().toStdString()
				<< " duration=" << player->duration() << " position=" << player->position() << " video=" << player->isVideoAvailable() << '\n';
			Require(player->error() == QMediaPlayer::NoError && player->duration() > 0 && player->position() > 0
				&& player->isVideoAvailable(), "Real playback did not advance");
			Require(studio.findChild<QPushButton *>("aiStudioButton")->isEnabled(), "Subtitle entry stayed disabled after load");
			player->pause(); const auto paused = player->position(); QTest::qWait(250);
			Require(qAbs(player->position() - paused) < 100, "Paused playback advanced");
			studio.findChild<QSlider *>("volumeSlider")->setValue(20);
			Require(player->volume() == 20, "Volume control failed");
			studio.findChild<QComboBox *>("rateCombo")->setCurrentIndex(5);
			player->play(); QElapsedTimer resuming; resuming.start();
			while (player->position() <= paused + 100 && resuming.elapsed() < 5000) { QTest::qWait(50); }
			QTest::qWait(250); const auto fastStart = player->position();
			QTest::qWait(800); const auto fastDelta = player->position() - fastStart; player->pause();
			std::cerr << "rate=" << player->playbackRate() << " steady_delta_ms=" << fastDelta << " over_wall_ms=800\n";
			Require(fastDelta > 1100 && fastDelta < 2200, "Steady 2x playback did not accelerate");
			studio.findChild<QSlider *>("seekSlider")->triggerAction(QAbstractSlider::SliderToMinimum);
			QTest::qWait(300); Require(player->position() < 300, "Keyboard seek was ignored");
			player->setPosition(player->duration() - 60); player->play(); QTest::qWait(350);
			studio.findChild<QSlider *>("seekSlider")->triggerAction(QAbstractSlider::SliderToMinimum);
			QTest::qWait(350); Require(player->position() < 300, "Seek after end of media was ignored");
			studio.openFile(app.arguments().last()); loading.restart();
			while (!studio.findChild<QPushButton *>("aiStudioButton")->isEnabled() && loading.elapsed() < 5000) { QTest::qWait(50); }
			Require(studio.findChild<QPushButton *>("aiStudioButton")->isEnabled(), "Reopening the same video left subtitle entry disabled");
			return 0;
		}
		auto *table = studio.findChild<QTableWidget *>("segmentsTable");
		studio.findChild<QPushButton *>("fullscreenButton")->click();
		Require(studio.isFullScreen(), "Fullscreen control detached the video instead of showing the preview window");
		studio.findChild<QPushButton *>("fullscreenButton")->click();
		Require(!studio.isFullScreen(), "Fullscreen did not restore the studio");
		Require(table && !studio.findChild<QPushButton *>("exportButton")->isEnabled(), "Empty project can export");
		Require(!studio.addSegment(source, 2, 1), "Reversed interval accepted");
		Require(studio.addSegment(source, 0, 3), "Valid interval rejected");
		Require(studio.splitSegment(0, 1.25), "Split rejected");
		Require(table->rowCount() == 2, "Split did not create two intervals");
		Require(!studio.splitSegment(0, 0), "Empty split accepted");
		table->selectRow(0); studio.findChild<QPushButton *>("removeSegmentButton")->click();
		Require(table->rowCount() == 1, "Segment removal failed");
		QEventLoop loop;
		rec::RECExportJob job(nullptr);
		bool done = false;
		bool success = true;
		job.m_finished = [&](bool ok, const QString &) { done = true; success = ok; loop.quit(); };
		const auto output = directory.filePath("cancel.mp4");
		job.start({{"segments", QJsonArray{QJsonObject{{"source", source}, {"in_sec", 0}, {"out_sec", 1}}}}}, output);
		job.cancel();
		QTimer::singleShot(5000, &loop, &QEventLoop::quit);
		if (!done) { loop.exec(); }
		Require(done && !success && !job.isActive(), "Cancelled export remained active");
		Require(!QFile::exists(output) && !QFile::exists(output + ".part"), "Cancelled export left a file");
		std::cout << "PASS: edit intervals, split boundaries, removal, export cancellation and temporary cleanup\n";
		return 0;
	}
	catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
}
