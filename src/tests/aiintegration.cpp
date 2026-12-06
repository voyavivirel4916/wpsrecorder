// aiintegration.cpp: Actual local ASR -> editable captions -> neural narration -> GUI export. Created 2026-12-03.
#include <iostream>
#include <stdexcept>
#include <QApplication>
#include <QCheckBox>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QLabel>
#include <QMediaPlayer>
#include <QProgressBar>
#include <QPushButton>
#include <QTableWidget>
#include <QTextEdit>
#include <QtTest/QTest>
#include "gui/studiowindow.h"
#include "gui/aiwindow.h"
#include "media/inferencejob.h"
namespace
{
void Require(bool value, const char *message) { if (!value) { throw std::runtime_error(message); } }
template<class Predicate> void Wait(Predicate predicate, int timeout = 120000)
{
	QElapsedTimer timer; timer.start();
	while (!predicate() && timer.elapsed() < timeout) { QTest::qWait(100); }
	Require(predicate(), "GUI operation timed out");
}
}
int main(int argc, char **argv)
{
	QApplication app(argc, argv);
	try
	{
		Require(argc == 3, "Provide source and unused output paths");
		const auto source = QString::fromLocal8Bit(argv[1]); const auto output = QString::fromLocal8Bit(argv[2]);
		rec::RECStudioWindow studio; studio.show(); studio.openFile(source);
		auto *player = studio.findChild<QMediaPlayer *>(); Wait([&] { return player->duration() > 1000; }, 10000); player->pause();
		studio.findChild<QPushButton *>("aiStudioButton")->click();
		auto *editor = studio.findChild<rec::RECAiWindow *>("aiWindow"); Require(editor, "No speech editor");
		auto *job = static_cast<rec::RECInferenceJob *>(editor->findChild<QObject *>("speechJob"));
		editor->findChild<QPushButton *>("recognizeButton")->click(); Wait([&] { return !job->isActive(); });
		auto *table = editor->findChild<QTableWidget *>("subtitleTable"); Require(table->rowCount() > 0, "Recognition did not populate timeline");
		table->item(0, 2)->setText(QString::fromUtf8("欢迎使用屏幕录制工具，字幕和配音测试。"));
		editor->findChild<QPushButton *>("applySubtitlesButton")->click();
		Require(studio.findChild<QCheckBox *>("burnSubtitles")->isChecked(), "Captions were not applied");
		editor->findChild<QTextEdit *>("narrationText")->setPlainText(QString::fromUtf8("欢迎使用屏幕录制工具，现在演示字幕与配音。"));
		editor->findChild<QPushButton *>("generateNarrationButton")->click(); Wait([&] { return !job->isActive(); });
		Require(studio.findChild<QCheckBox *>("mixNarration")->isChecked(), "Narration was not applied");
		editor->close(); Require(studio.addSegment(source, 0, player->duration() / 1000.0), "Cannot create export interval");
		studio.startExport(output); Wait([&] { return studio.findChild<QPushButton *>("exportButton")->isEnabled(); });
		Require(QFileInfo(output).size() > 10000, "GUI did not produce an export");
		player->setPosition(1200); QTest::qWait(800); player->pause();
		Require(studio.findChild<QLabel *>("subtitleOverlay")->isVisible(), "Soft subtitle overlay missing");
		std::cout << "READY: GUI recognition, correction, narration and export passed; soft subtitle preview visible\n" << std::flush;
		QTest::qWait(40000); return 0;
	}
	catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
}
