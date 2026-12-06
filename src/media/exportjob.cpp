// exportjob.cpp: Probe intervals, normalize media, encode and atomically publish. Created 2026-12-03.
#include "exportjob.h"
#include "subtitles.h"

#include <cmath>
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>

namespace rec
{
namespace
{
double Number(const QJsonObject &object, const char *key, double fallback)
{
	const auto value = object.value(key);
	if (value.isUndefined()) { return fallback; }
	if (!value.isDouble() || !std::isfinite(value.toDouble())) { throw std::runtime_error("Invalid numeric project field"); }
	return value.toDouble();
}
QString Decimal(double value) { return QString::number(value, 'f', 6); }
QString Tool(const char *name) { return QCoreApplication::applicationDirPath() + '/' + name + ".exe"; }
}

RECExportJob::RECExportJob(QObject *parent) : QObject(parent)
{
	m_timeout.setSingleShot(true);
	connect(&m_timeout, &QTimer::timeout, this, [this] { m_stderr += "\nMedia tool made no progress for 60 seconds"; m_process.kill(); });
	connect(&m_process, &QProcess::readyReadStandardOutput, this, [this] { readOutput(); });
	connect(&m_process, &QProcess::readyReadStandardError, this, [this]
	{
		m_stderr += m_process.readAllStandardError();
		if (m_stderr.size() > 8000) { m_stderr = m_stderr.right(8000); }
	});
	connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error)
	{
		if (error == QProcess::FailedToStart) { complete(false, "Cannot start media tool: " + m_process.errorString()); }
	});
	connect(&m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
		this, [this](int code, QProcess::ExitStatus status) { processFinished(code, status); });
}

RECExportJob::~RECExportJob()
{
	m_active = false;
	if (m_process.state() != QProcess::NotRunning) { m_process.kill(); m_process.waitForFinished(3000); }
	if (m_ownsTemporary) { QFile::remove(m_temporary); }
}

bool RECExportJob::isActive() const { return m_active; }

void RECExportJob::start(const QJsonObject &project, const QString &output)
{
	if (m_active) { return; }
	m_active = true;
	m_cancelled = false;
	m_encoding = false;
	m_verifying = false;
	m_probeIndex = 0;
	m_duration = 0;
	m_hasAudio.clear();
	m_stdout.clear();
	m_stderr.clear();
	m_project = project;
	m_segments = project.value("segments").toArray();
	m_output = QFileInfo(output).absoluteFilePath();
	m_temporary = m_output + ".part";
	try
	{
		const double width = Number(project, "width", 1920);
		const double height = Number(project, "height", 1080);
		const double fps = Number(project, "fps", 30);
		const double bitrate = Number(project, "bitrate_kbps", 6000);
		if (width < 64 || width > 3840 || height < 64 || height > 2160 || std::fmod(width, 2) || std::fmod(height, 2)
			|| fps < 1 || fps > 60 || std::floor(fps) != fps || bitrate < 100 || bitrate > 100000)
		{
			throw std::runtime_error("Export settings are outside supported bounds");
		}
		m_project["width"] = width; m_project["height"] = height; m_project["fps"] = fps; m_project["bitrate_kbps"] = bitrate;
		if (m_segments.isEmpty() || m_segments.size() > 32) { throw std::runtime_error("Export requires 1 to 32 segments"); }
		const auto extension = QFileInfo(output).suffix().toLower();
		if (!QStringList{"mp4", "mov", "avi", "flv", "wav"}.contains(extension)) { throw std::runtime_error("Unsupported export format"); }
		if (output.isEmpty() || QFileInfo::exists(m_output) || !QFileInfo(m_output).dir().exists())
		{
			throw std::runtime_error("Export destination exists or its directory is missing");
		}
		for (const auto &entry : m_segments)
		{
			const auto segment = entry.toObject();
			const double first = Number(segment, "in_sec", 0);
			const double last = Number(segment, "out_sec", -1);
			if (!entry.isObject() || !QFileInfo(segment.value("source").toString()).isFile()
				|| first < 0 || last - first < 1.0 / fps || last > 86400)
			{
				throw std::runtime_error("Invalid source or segment interval");
			}
		}
		QFile reservation(m_temporary);
		if (!reservation.open(QIODevice::WriteOnly | QIODevice::NewOnly)) { throw std::runtime_error("Cannot reserve export temporary file"); }
		m_ownsTemporary = true;
		reservation.close();
		probeNext();
	}
	catch (const std::exception &error) { complete(false, QString::fromUtf8(error.what())); }
}

void RECExportJob::probeNext()
{
	if (m_probeIndex == m_segments.size())
	{
		try { encode(); } catch (const std::exception &error) { complete(false, QString::fromUtf8(error.what())); }
		return;
	}
	m_stdout.clear();
	m_stderr.clear();
	const auto source = m_segments.at(m_probeIndex).toObject().value("source").toString();
	m_process.start(Tool("ffprobe"), {"-v", "error", "-show_streams", "-show_format", "-of", "json", source});
	m_timeout.start(60000);
}

void RECExportJob::readOutput()
{
	if (!m_active) { m_process.readAllStandardOutput(); return; }
	m_stdout += m_process.readAllStandardOutput();
	if (!m_encoding || m_verifying)
	{
		if (m_stdout.size() > 1024 * 1024) { m_stderr += "Oversized media metadata"; m_process.kill(); }
		return;
	}
	while (m_stdout.contains('\n'))
	{
		const int end = m_stdout.indexOf('\n');
		const auto line = m_stdout.left(end).trimmed();
		m_stdout.remove(0, end + 1);
		if (line.startsWith("out_time_us="))
		{
			m_timeout.start(60000);
			if (m_progress) { m_progress(qBound(0.0, line.mid(12).toDouble() / 1000000 / m_duration, .999)); }
		}
	}
	if (m_stdout.size() > 8192) { m_stdout = m_stdout.right(8192); }
}

void RECExportJob::processFinished(int exitCode, QProcess::ExitStatus status)
{
	if (!m_active) { return; }
	m_timeout.stop();
	readOutput();
	m_stderr += m_process.readAllStandardError();
	if (m_cancelled) { complete(false, "Export cancelled"); return; }
	if (exitCode || status != QProcess::NormalExit) { complete(false, QString::fromUtf8(m_stderr.right(8000))); return; }
	if (m_verifying)
	{
		const auto result = QJsonDocument::fromJson(m_stdout).object();
		bool video = false; bool audio = false;
		for (const auto &entry : result.value("streams").toArray())
		{
			const auto stream = entry.toObject();
			const bool packets = stream.value("nb_read_packets").toString().toLongLong() > 0;
			video = video || (packets && stream.value("codec_type").toString() == "video");
			audio = audio || (packets && stream.value("codec_type").toString() == "audio");
		}
		const double duration = result.value("format").toObject().value("duration").toString().toDouble();
		const double tolerance = std::max(.25, 2.0 * m_segments.size() / m_project.value("fps").toDouble());
		if (!audio || (!video && QFileInfo(m_output).suffix().toLower() != "wav") || !std::isfinite(duration)
			|| duration <= 0 || std::abs(duration - m_duration) > tolerance)
		{
			complete(false, "Export contains empty streams or an unexpected duration"); return;
		}
		complete(true, m_output); return;
	}
	if (m_encoding)
	{
		m_verifying = true; m_stdout.clear(); m_stderr.clear();
		m_process.start(Tool("ffprobe"), {"-v", "error", "-count_packets", "-show_entries",
			"stream=codec_type,nb_read_packets:format=duration", "-of", "json", m_temporary});
		m_timeout.start(60000); return;
	}
	const auto document = QJsonDocument::fromJson(m_stdout);
	bool video = false;
	bool audio = false;
	double duration = document.object().value("format").toObject().value("duration").toString().toDouble();
	for (const auto &stream : document.object().value("streams").toArray())
	{
		const auto object = stream.toObject();
		video = video || object.value("codec_type").toString() == "video";
		audio = audio || object.value("codec_type").toString() == "audio";
	}
	auto segment = m_segments.at(m_probeIndex).toObject();
	const double first = segment.value("in_sec").toDouble();
	const double last = segment.value("out_sec").toDouble();
	if (!video || !std::isfinite(duration) || duration <= first || last > duration + .04)
	{
		complete(false, "Segment exceeds source duration or source has no video"); return;
	}
	segment["in_sec"] = first;
	segment["out_sec"] = std::min(last, duration);
	const auto frameCount = qMax<qint64>(1, qRound64((std::min(last, duration) - first) * m_project.value("fps").toDouble()));
	segment["output_frames"] = static_cast<double>(frameCount);
	segment["output_duration_sec"] = frameCount / m_project.value("fps").toDouble();
	m_segments[m_probeIndex] = segment;
	m_duration += segment.value("output_duration_sec").toDouble();
	m_hasAudio.append(audio);
	++m_probeIndex;
	probeNext();
}

void RECExportJob::encode()
{
	m_encoding = true;
	m_stdout.clear(); m_stderr.clear();
	QStringList arguments{"-hide_banner", "-nostdin", "-v", "error", "-xerror", "-y", "-filter_complex_threads", "2"};
	QStringList filters;
	QString join;
	const auto width = QString::number(m_project.value("width").toInt());
	const auto height = QString::number(m_project.value("height").toInt());
	const auto fps = QString::number(m_project.value("fps").toInt());
	for (int index = 0; index < m_segments.size(); ++index)
	{
		const auto segment = m_segments.at(index).toObject();
		arguments << "-threads" << "2" << "-i" << QFileInfo(segment.value("source").toString()).absoluteFilePath();
		const auto start = Decimal(segment.value("in_sec").toDouble());
		const auto end = Decimal(segment.value("out_sec").toDouble());
		const auto length = Decimal(segment.value("output_duration_sec").toDouble());
		const auto frames = QString::number(segment.value("output_frames").toInt());
		// Both streams retain the same cut origin, including leading gaps in the source audio.
		filters << QString("[%1:v:0]trim=start=%2:end=%3,setpts=PTS-%2/TB,scale=%4:%5:force_original_aspect_ratio=decrease:force_divisible_by=2,pad=%4:%5:(ow-iw)/2:(oh-ih)/2,setsar=1,fps=%6:start_time=0,tpad=stop_mode=clone:stop_duration=1,trim=end_frame=%7,setpts=N/(%6*TB),format=yuv420p[v%1]")
			.arg(index).arg(start, end, width, height, fps, frames);
		if (m_hasAudio.at(index))
		{
			filters << QString("[%1:a:0]atrim=start=%2:end=%3,asetpts=PTS-%2/TB,aresample=48000:first_pts=0,aformat=sample_fmts=fltp:channel_layouts=stereo,apad,atrim=duration=%4[a%1]")
				.arg(index).arg(start, end, length);
		}
		else { filters << QString("anullsrc=r=48000:cl=stereo,atrim=duration=%1[a%2]").arg(length).arg(index); }
		join += QString("[v%1][a%1]").arg(index);
	}
	const auto subtitlePath = m_project.value("subtitle_file").toString();
	const auto voicePath = m_project.value("narration_file").toString();
	filters << join + QString("concat=n=%1:v=1:a=1[%2][%3]").arg(m_segments.size())
		.arg(subtitlePath.isEmpty() ? "vout" : "vjoined", voicePath.isEmpty() ? "aout" : "aoriginal");
	if (!subtitlePath.isEmpty())
	{
		QFile file(subtitlePath); if (!file.open(QIODevice::ReadOnly) || file.size() > 4 * 1024 * 1024) { throw std::runtime_error("Cannot read subtitles"); }
		const auto cues = ParseSrt(QString::fromUtf8(file.readAll())); QVector<RECSubtitle> outputCues; double offset = 0;
		const auto subtitleSource = QFileInfo(m_project.value("subtitle_source").toString()).absoluteFilePath();
		for (const auto &entry : m_segments)
		{
			const auto segment = entry.toObject(); const double first = segment.value("in_sec").toDouble(); const double last = segment.value("out_sec").toDouble();
			if (m_project.value("subtitle_source").toString().isEmpty() || QFileInfo(segment.value("source").toString()).absoluteFilePath() == subtitleSource)
			{
				for (const auto &cue : cues)
				{
					const double start = std::max(first, cue.m_start / 1000.0); const double end = std::min(std::min(last, first + segment.value("output_duration_sec").toDouble()), cue.m_end / 1000.0);
					if (end > start) { outputCues.append(RECSubtitle{qRound64((offset + start - first) * 1000), qRound64((offset + end - first) * 1000), cue.m_text}); }
				}
			}
			offset += segment.value("output_duration_sec").toDouble();
		}
		QSaveFile output(m_filterStorage.filePath("subtitles.srt")); const auto bytes = WriteSrt(outputCues).toUtf8();
		if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit()) { throw std::runtime_error("Cannot prepare subtitle timeline"); }
		m_process.setWorkingDirectory(m_filterStorage.path());
		filters << (outputCues.isEmpty() ? "[vjoined]null[vout]" : "[vjoined]subtitles=filename=subtitles.srt:force_style='FontName=Microsoft YaHei,FontSize=24,Outline=2,MarginV=20'[vout]");
	}
	if (!voicePath.isEmpty())
	{
		if (!QFileInfo(voicePath).isFile()) { throw std::runtime_error("Narration audio is missing"); }
		const double originalGain = Number(m_project, "original_gain", 1); const double voiceGain = Number(m_project, "narration_gain", 1);
		const double delay = Number(m_project, "narration_offset_sec", 0);
		if (originalGain < 0 || originalGain > 2 || voiceGain < 0 || voiceGain > 2 || delay < 0 || delay > m_duration) { throw std::runtime_error("Invalid narration mix settings"); }
		arguments << "-i" << QFileInfo(voicePath).absoluteFilePath();
		filters << QString("[%1:a:0]aresample=48000,asetpts=PTS-STARTPTS,adelay=%2:all=1,volume=%3[voice]").arg(m_segments.size()).arg(qRound64(delay * 1000)).arg(Decimal(voiceGain));
		filters << QString("[aoriginal]volume=%1[original];[original][voice]amix=inputs=2:duration=first:normalize=0,alimiter=limit=0.95:level=false:latency=true[aout]").arg(Decimal(originalGain));
	}
	const auto format = QFileInfo(m_output).suffix().toLower();
	if (format == "wav") { filters << "[vout]nullsink"; }
	arguments << "-filter_complex" << filters.join(';');
	if (format == "wav") { arguments << "-map" << "[aout]" << "-c:a" << "pcm_s16le"; }
	else
	{
		arguments << "-map" << "[vout]" << "-map" << "[aout]" << "-c:v" << (format == "avi" ? "mpeg4" : "libopenh264")
			<< "-b:v" << QString::number(m_project.value("bitrate_kbps").toInt()) + "k" << "-pix_fmt" << "yuv420p"
			<< "-c:a" << (format == "avi" ? "libmp3lame" : "aac") << "-b:a" << "192k";
	}
	if (format == "mp4" || format == "mov") { arguments << "-movflags" << "+faststart"; }
	arguments << "-threads" << "4" << "-progress" << "pipe:1" << "-nostats" << "-f" << format << m_temporary;
	m_process.start(Tool("ffmpeg"), arguments);
	m_timeout.start(60000);
}

void RECExportJob::cancel()
{
	if (!m_active) { return; }
	m_cancelled = true;
	if (m_process.state() == QProcess::NotRunning) { complete(false, "Export cancelled"); }
	else { m_process.kill(); }
}

void RECExportJob::complete(bool success, const QString &message)
{
	if (!m_active) { return; }
	m_timeout.stop();
	QString result = message;
	if (success && (!QFileInfo::exists(m_temporary) || !QFile::rename(m_temporary, m_output)))
	{
		success = false; result = "Cannot publish export without overwriting an existing file";
	}
	if (m_ownsTemporary && !success) { QFile::remove(m_temporary); }
	m_ownsTemporary = false;
	m_active = false;
	if (success && m_progress) { m_progress(1); }
	if (m_finished) { m_finished(success, result); }
}

QJsonObject RunExport(const QString &projectPath, const QString &output)
{
	QFile file(projectPath);
	if (!file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024) { throw std::runtime_error("Cannot read bounded export project"); }
	const auto document = QJsonDocument::fromJson(file.readAll());
	if (!document.isObject()) { throw std::runtime_error("Export project must be a JSON object"); }
	QEventLoop loop;
	RECExportJob job(nullptr);
	bool done = false;
	bool success = false;
	QString message;
	job.m_finished = [&](bool ok, const QString &result) { done = true; success = ok; message = result; loop.quit(); };
	job.m_progress = [](double progress) { std::cerr << "export_progress=" << progress << '\n'; };
	job.start(document.object(), output);
	if (!done) { loop.exec(); }
	if (!success) { throw std::runtime_error(message.toStdString()); }
	return {{"ok", true}, {"output", message}};
}
}
