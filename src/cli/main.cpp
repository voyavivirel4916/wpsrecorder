// main.cpp: Unicode command parsing and one-line JSON report. Created 2026-12-02.
#include <iostream>
#include <stdexcept>
#include <QCoreApplication>
#include <QCommandLineParser>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QFileInfo>
#include "service.h"
#include "audioinfo.h"
#include "capturetools.h"
#include "media/exportjob.h"
#include "media/inferencejob.h"
#include <Windows.h>
#include <winrt/base.h>
#include "core/session.h"

namespace
{
int ParseInteger(const QString &text, int minimum, int maximum, const char *label)
{
	bool valid = false;
	const int value = text.toInt(&valid);
	if (!valid || value < minimum || value > maximum)
	{
		throw std::runtime_error(std::string("Invalid ") + label);
	}
	return value;
}

rec::RECConfig ParseConfig(const QCommandLineParser &parser)
{
	if ((!parser.isSet("record") && !parser.isSet("start") && !parser.isSet("screenshot")) || (parser.isSet("record") && !parser.isSet("duration")) || !parser.isSet("output"))
	{
		throw std::runtime_error("Use --record --duration SECONDS --output FILE.mp4");
	}
	if (!QStringList{"none", "mic", "system", "mix"}.contains(parser.value("audio"))) { throw std::runtime_error("Invalid audio source; use none/mic/system/mix"); }
	rec::RECConfig config;
	config.m_audio = parser.value("audio").toStdString();
	config.m_durationSeconds = parser.isSet("screenshot") ? 1 : parser.isSet("start") ? 0 : ParseInteger(parser.value("duration"), 1, 3600, "duration (1..3600)");
	config.m_fps = ParseInteger(parser.value("fps"), 1, 60, "FPS (1..60)");
	config.m_bitrateKbps = ParseInteger(parser.value("bitrate"), 100, 100000, "bitrate (100..100000 kbps)");
	const auto match = QRegularExpression("^([0-9]+)x([0-9]+)$").match(parser.value("res"));
	if (!match.hasMatch()) { throw std::runtime_error("Resolution must be WIDTHxHEIGHT"); }
	config.m_width = ParseInteger(match.captured(1), 64, 3840, "width (64..3840)");
	config.m_height = ParseInteger(match.captured(2), 64, 2160, "height (64..2160)");
	if (config.m_width % 2 || config.m_height % 2) { throw std::runtime_error("Resolution must have even dimensions"); }
	config.m_output = std::filesystem::path(QFileInfo(parser.value("output")).absoluteFilePath().toStdWString());
	if (parser.isSet("overlay-state"))
	{
		if (parser.value("overlay-state").isEmpty()) { throw std::runtime_error("Overlay state path is empty"); }
		config.m_overlayState = QFileInfo(parser.value("overlay-state")).absoluteFilePath().toStdWString();
	}
	if (config.m_output.extension() != (parser.isSet("screenshot") ? L".png" : L".mp4")) { throw std::runtime_error("Output extension must match the operation (.mp4 or .png)"); }
	if (parser.isSet("window-handle") && parser.isSet("region")) { throw std::runtime_error("Window and region are mutually exclusive"); }
	if (parser.isSet("window-handle"))
	{
		bool valid = false;
		config.m_windowHandle = parser.value("window-handle").toULongLong(&valid, 0);
		if (!valid || !config.m_windowHandle) { throw std::runtime_error("Invalid window handle"); }
	}
	if (parser.isSet("region"))
	{
		const auto parts = parser.value("region").split(',');
		if (parts.size() != 4) { throw std::runtime_error("Region must be x,y,width,height in physical pixels"); }
		config.m_regionX = ParseInteger(parts[0], -100000, 100000, "region x");
		config.m_regionY = ParseInteger(parts[1], -100000, 100000, "region y");
		config.m_regionWidth = ParseInteger(parts[2], 2, 16384, "region width");
		config.m_regionHeight = ParseInteger(parts[3], 2, 16384, "region height");
	}
	return config;
}
}

int main(int argc, char **argv)
{
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	QCoreApplication app(argc, argv);
	QCoreApplication::setApplicationName("wpsrecorder_cli");
	QCoreApplication::setApplicationVersion(REC_VERSION);
	QCommandLineParser parser;
	parser.setApplicationDescription("Background screen recorder with WASAPI audio");
	parser.addHelpOption();
	parser.addVersionOption();
	parser.addOption({"audio-diagnostics", "Inspect default audio endpoint mute and volume"});
	parser.addOption({"list-windows", "List visible selectable windows"});
	parser.addOption({"window-handle", "Capture a window by HWND from --list-windows", "handle"});
	parser.addOption({"region", "Physical desktop rectangle", "x,y,width,height"});
	parser.addOption({"overlay-state", "Atomic JSON annotations/camera state", "path"});
	parser.addOption({"record", "Record for a fixed duration"});
	for (const auto &command : QStringList{"start", "stop", "status", "pause", "resume", "screenshot", "export", "transcribe", "narrate"})
	{
		parser.addOption({command, "Recording control: " + command});
	}
	parser.addOption({"expected-token", "Only control the matching recording session", "token"});
	parser.addOption({"worker", "Internal worker mode"});
	parser.addOption({"session-token", "Internal startup identity", "token"});
	parser.addOption({"duration", "Duration in seconds", "seconds"});
	parser.addOption({"project", "JSON edit project for --export", "path"});
	parser.addOption({"output", "Output MP4 path", "path"});
	parser.addOption({"res", "Output resolution", "WIDTHxHEIGHT", "1920x1080"});
	parser.addOption({"fps", "Output frame rate", "number", "30"});
	parser.addOption({"bitrate", "Video bitrate in kbps", "number", "6000"});
	parser.addOption({"audio", "Audio: none, mic, system, mix", "source", "none"});
	if (!parser.parse(app.arguments()))
	{
		std::cerr << parser.errorText().toStdString() << '\n';
		return 1;
	}
	if (parser.isSet("help")) { parser.showHelp(); }
	if (parser.isSet("version")) { std::cout << "wpsrecorder_cli " << REC_VERSION << '\n'; return 0; }
	try
	{
		if (parser.isSet("list-windows"))
		{
			std::cout << QJsonDocument(rec::ListWindows()).toJson(QJsonDocument::Compact).constData() << '\n';
			return 0;
		}
		if (parser.isSet("audio-diagnostics"))
		{
			std::cout << QJsonDocument(rec::AudioDiagnostics()).toJson(QJsonDocument::Compact).constData() << '\n';
			return 0;
		}
		if (!parser.positionalArguments().isEmpty()) { throw std::runtime_error("Unexpected positional arguments"); }
		int commands = 0;
		QString selected;
		for (const auto &command : QStringList{"record", "start", "stop", "status", "pause", "resume", "screenshot", "export", "transcribe", "narrate"})
		{
			if (parser.isSet(command)) { ++commands; selected = command; }
		}
		if (commands != 1) { throw std::runtime_error("Choose exactly one recording command"); }
		QJsonObject json;
		if (selected == "export") { json = rec::RunExport(parser.value("project"), parser.value("output")); }
		else if (selected == "transcribe" || selected == "narrate") { json = rec::RunInference(selected, parser.value("project"), parser.value("output")); }
		else if (selected == "screenshot") { json = rec::Screenshot(ParseConfig(parser)); }
		else if (selected == "record" || selected == "start")
		{
			const auto config = ParseConfig(parser);
			if (parser.isSet("worker"))
			{
				if (parser.value("session-token").isEmpty()) { throw std::runtime_error("Missing worker identity"); }
				return rec::RunWorker(config, parser.value("session-token"));
			}
			json = rec::StartRemote(config, selected == "record");
		}
		else
		{
			json = parser.isSet("expected-token") ? rec::RemoteSessionCommand(selected, parser.value("expected-token"))
				: rec::RemoteCommand(selected);
		}
		std::cout << QJsonDocument(json).toJson(QJsonDocument::Compact).constData() << '\n';
		return 0;
	}
	catch (const winrt::hresult_error &error)
	{
		std::cerr << "Windows audio/capture error: " << winrt::to_string(error.message()) << '\n';
		return 1;
	}
	catch (const std::exception &error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
}
