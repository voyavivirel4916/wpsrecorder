// subtitletest.cpp: Subtitle boundaries and editor integration. Created 2026-12-03.
#include <iostream>
#include <stdexcept>
#include <QApplication>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include "gui/studiowindow.h"
#include "gui/aiwindow.h"
#include "media/subtitles.h"
namespace
{
void Require(bool value, const char *message) { if (!value) { throw std::runtime_error(message); } }
}
int main(int argc, char **argv)
{
	QApplication app(argc, argv);
	try
	{
		const auto cues = rec::ParseSrt(QString::fromUtf8("1\r\n00:00:01,000 --> 00:00:02,000\r\n字幕\r\n\r\n2\r\n00:00:01,500 --> 00:00:03,000\r\nOverlap\r\n"));
		Require(cues.size() == 2 && rec::SubtitleAt(cues, 999).isEmpty(), "Premature subtitle");
		Require(rec::SubtitleAt(cues, 1500).contains("Overlap") && rec::SubtitleAt(cues, 2000) == "Overlap", "Subtitle boundaries/overlap");
		Require(rec::ParseSrt(rec::WriteSrt(cues)).size() == 2, "SRT round trip");
		bool rejected = false;
		try { rec::ParseSrt("1\n00:61:00,000 --> 00:62:00,000\nInvalid\n"); } catch (...) { rejected = true; }
		Require(rejected, "Invalid minutes accepted");
		rec::RECStudioWindow studio;
		Require(studio.findChild<QPushButton *>("aiStudioButton"), "Subtitle/narration studio entry missing");
		rec::RECAiWindow editor("fixture.mp4", 10, nullptr);
		auto *table = editor.findChild<QTableWidget *>("subtitleTable");
		table->setRowCount(1); table->setItem(0, 0, new QTableWidgetItem("nan"));
		table->setItem(0, 1, new QTableWidgetItem("2")); table->setItem(0, 2, new QTableWidgetItem("Hello"));
		bool applied = false; editor.m_subtitlesReady = [&](const QString &, const QVector<rec::RECSubtitle> &) { applied = true; };
		editor.findChild<QPushButton *>("applySubtitlesButton")->click(); Require(!applied, "NaN timeline accepted");
		table->item(0, 0)->setText("1"); editor.findChild<QPushButton *>("applySubtitlesButton")->click(); Require(applied, "Valid subtitle edit rejected");
		std::cout << "PASS: SRT roundtrip, overlap boundaries, invalid times and editor application\n"; return 0;
	}
	catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
}
