// inferencejob.cpp: Local Whisper recognition and neural Chinese narration. Created 2026-12-03.
#include "inferencejob.h"
#include "subtitles.h"
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
namespace rec
{
RECInferenceJob::RECInferenceJob(QObject *parent) : QObject(parent)
{
	m_timeout.setSingleShot(true); m_timeout.setInterval(120000);
	connect(&m_timeout, &QTimer::timeout, this, [this] { m_log += "\nSpeech tool timed out"; m_process.kill(); });
	connect(&m_process, &QProcess::readyReadStandardError, this, [this] { m_log += m_process.readAllStandardError(); m_log = m_log.right(8000); m_timeout.start(); });
	connect(&m_process, &QProcess::readyReadStandardOutput, this, [this] { m_process.readAllStandardOutput(); m_timeout.start(); });
	connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error)
	{
		if (error == QProcess::FailedToStart) { complete(false, "Cannot start offline speech tool: " + m_process.errorString()); }
	});
	connect(&m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, [this](int code, QProcess::ExitStatus status)
	{
		if (!m_active) { return; }
		m_timeout.stop(); m_log += m_process.readAllStandardError();
		if (m_cancelled || code || status != QProcess::NormalExit) { complete(false, m_cancelled ? "Cancelled" : QString::fromUtf8(m_log.right(8000))); return; }
		++m_stage; next();
	});
}
RECInferenceJob::~RECInferenceJob()
{
	m_active = false; m_timeout.stop();
	if (m_process.state() != QProcess::NotRunning) { m_process.kill(); m_process.waitForFinished(3000); }
	if (m_ownsTemporary) { QFile::remove(m_temporary); }
}
bool RECInferenceJob::isActive() const { return m_active; }
void RECInferenceJob::cancel() { if (!m_active) { return; } m_cancelled = true; if (m_process.state() == QProcess::NotRunning) { complete(false, "Cancelled"); } else { m_process.kill(); } }
void RECInferenceJob::start(const QString &kind, const QJsonObject &options, const QString &output)
{
	if (m_active) { return; }
	m_active = true; m_cancelled = false; m_kind = kind; m_options = options; m_stage = 0; m_log.clear();
	m_output = QFileInfo(output).absoluteFilePath(); m_temporary = m_output + ".part";
	if ((kind != "transcribe" && kind != "narrate") || QFileInfo::exists(m_output) || output.isEmpty()
		|| QFileInfo(m_output).suffix().toLower() != (kind == "transcribe" ? "srt" : "wav"))
	{
		complete(false, "Choose an unused .srt or .wav destination"); return;
	}
	if (kind == "transcribe" && !QFileInfo(options.value("source").toString()).isFile()) { complete(false, "Source video is missing"); return; }
	const auto text = options.value("text").toString().trimmed();
	const double speed = options.value("speed").toDouble(1); const double volume = options.value("volume").toDouble(1);
	if (kind == "narrate" && (text.isEmpty() || text.size() > 1000 || !std::isfinite(speed) || speed < .5 || speed > 2
		|| !std::isfinite(volume) || volume < 0 || volume > 2)) { complete(false, "Invalid narration text, speed or volume"); return; }
	QFile reservation(m_temporary);
	if (!reservation.open(QIODevice::WriteOnly | QIODevice::NewOnly)) { complete(false, "Cannot reserve speech output"); return; }
	m_ownsTemporary = true; reservation.close(); next();
}
void RECInferenceJob::next()
{
	const auto app = QCoreApplication::applicationDirPath();
	const auto wave = m_storage.filePath("speech.wav");
	QString program = app + "/ffmpeg.exe";
	QStringList arguments;
	if (m_kind == "transcribe")
	{
		if (m_stage == 0)
		{
			arguments = QStringList{"-v", "error", "-nostdin", "-y", "-i", m_options.value("source").toString(), "-t", "7200", "-vn", "-ar", "16000", "-ac", "1", "-c:a", "pcm_s16le", wave};
		}
		else if (m_stage == 1)
		{
			program = app + "/ai/whisper/whisper-cli.exe"; m_process.setWorkingDirectory(app + "/ai/whisper");
			const auto language = m_options.value("language").toString("zh");
			if (!QStringList{"zh", "en", "auto"}.contains(language)) { complete(false, "Unsupported recognition language"); return; }
			arguments = QStringList{"-m", "ggml-base.bin", "-f", wave, "-l", language, "-t", "4", "-osrt", "-of", m_storage.filePath("subtitles")};
		}
		else
		{
			QFile subtitles(m_storage.filePath("subtitles.srt"));
			try
			{
				if (!subtitles.open(QIODevice::ReadOnly) || subtitles.size() > 4 * 1024 * 1024) { throw std::runtime_error("Cannot read generated subtitles"); }
				const auto bytes = subtitles.readAll(); if (ParseSrt(QString::fromUtf8(bytes)).isEmpty()) { throw std::runtime_error("No speech was recognized"); }
				QFile output(m_temporary); if (!output.open(QIODevice::WriteOnly | QIODevice::Truncate) || output.write(bytes) != bytes.size() || !output.flush()) { throw std::runtime_error("Cannot save subtitles"); }
				output.close(); complete(true, m_output);
			}
			catch (const std::exception &error) { complete(false, QString::fromUtf8(error.what())); }
			return;
		}
	}
	else
	{
		if (m_stage == 0)
		{
			const bool multi = m_options.value("voice").toString() == "aishell3";
			const int speaker = m_options.value("speaker").toInt();
			if (speaker < 0 || speaker > (multi ? 173 : 0)) { complete(false, "Invalid voice speaker"); return; }
			program = app + "/ai/sherpa/sherpa-onnx-offline-tts.exe";
			m_process.setWorkingDirectory(app + (multi ? "/ai/aishell3" : "/ai/melo"));
			arguments = QStringList{"--vits-model=" + QString(multi ? "vits-aishell3.int8.onnx" : "model.onnx"), "--vits-tokens=tokens.txt", "--vits-lexicon=lexicon.txt", "--num-threads=4",
				"--sid=" + QString::number(speaker), "--speed=" + QString::number(m_options.value("speed").toDouble(1)), "--output-filename=" + wave, m_options.value("text").toString()};
		}
		else if (m_stage == 1)
		{
			arguments = QStringList{"-v", "error", "-nostdin", "-y", "-i", wave, "-af", "volume=" + QString::number(m_options.value("volume").toDouble(1)),
				"-ar", "48000", "-ac", "2", "-c:a", "pcm_s16le", "-f", "wav", m_temporary};
		}
		else { if (QFileInfo(m_temporary).size() <= 44) { complete(false, "Narration contains no samples"); } else { complete(true, m_output); } return; }
	}
	if (m_progress) { m_progress(m_stage == 0 ? .05 : .6); }
	m_log.clear(); m_process.start(program, arguments); m_timeout.start();
}
void RECInferenceJob::complete(bool success, const QString &message)
{
	if (!m_active) { return; }
	m_timeout.stop(); QString result = message;
	if (success && !QFile::rename(m_temporary, m_output)) { success = false; result = "Cannot publish speech output"; }
	if (m_ownsTemporary && !success) { QFile::remove(m_temporary); }
	m_ownsTemporary = false; m_active = false;
	if (success && m_progress) { m_progress(1); }
	if (m_finished) { m_finished(success, result); }
}
QJsonObject RunInference(const QString &kind, const QString &project, const QString &output)
{
	QFile file(project); if (!file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024) { throw std::runtime_error("Cannot read speech project"); }
	const auto document = QJsonDocument::fromJson(file.readAll()); if (!document.isObject()) { throw std::runtime_error("Speech project must be an object"); }
	QEventLoop loop; RECInferenceJob job(nullptr); bool done = false; bool success = false; QString message;
	job.m_finished = [&](bool ok, const QString &result) { done = true; success = ok; message = result; loop.quit(); };
	job.start(kind, document.object(), output); if (!done) { loop.exec(); }
	if (!success) { throw std::runtime_error(message.toStdString()); }
	return {{"ok", true}, {"output", message}};
}
}
