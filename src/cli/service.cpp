// service.cpp: Local IPC, joined recording thread and process metrics. Created 2026-12-02.
#include "service.h"
#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>
#include <stdexcept>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QPointer>
#include <QProcess>
#include <QTimer>
#include <QUuid>
#include <Windows.h>
#include <psapi.h>
#include <winrt/base.h>
#include "core/session.h"

namespace rec
{
namespace
{
QString ServerName()
{
	DWORD session = 0;
	ProcessIdToSessionId(GetCurrentProcessId(), &session);
	const auto identity = qgetenv("USERDOMAIN") + '/' + qgetenv("USERNAME") + '/' + QByteArray::number(static_cast<qulonglong>(session));
	return "wpsrecorder_v1_" + QCryptographicHash::hash(identity, QCryptographicHash::Sha256).toHex().left(20);
}

void Send(QLocalSocket *socket, const QJsonObject &json)
{
	if (!socket) { return; }
	socket->write(QJsonDocument(json).toJson(QJsonDocument::Compact) + '\n');
	socket->flush();
	socket->disconnectFromServer();
}

QJsonObject Idle()
{
	return {{"ok", true}, {"state", "idle"}, {"duration_sec", 0}, {"frames_written", 0},
		{"avg_fps", 0}, {"mem_mb", 0}, {"cpu_pct", 0}, {"paused", false}};
}

QJsonObject RequestBound(const QString &command, int timeout, bool idleAllowed, const QString &expectedToken)
{
	QLocalSocket socket;
	socket.connectToServer(ServerName());
	if (!socket.waitForConnected(300))
	{
		if (idleAllowed) { return Idle(); }
		throw std::runtime_error("No recording service is running");
	}
	socket.write(QJsonDocument(QJsonObject{{"command", command}, {"expected_token", expectedToken}}).toJson(QJsonDocument::Compact) + '\n');
	if (!socket.waitForBytesWritten(1000)) { throw std::runtime_error("Cannot send control request"); }
	QElapsedTimer timer;
	timer.start();
	QByteArray response;
	while (!response.contains('\n') && timer.elapsed() < timeout)
	{
		if (socket.bytesAvailable() || socket.waitForReadyRead(200)) { response += socket.readAll(); }
		if (response.size() > 65536) { throw std::runtime_error("Oversized service response"); }
		if (socket.state() == QLocalSocket::UnconnectedState && !response.contains('\n')) { break; }
	}
	QJsonParseError error{};
	const auto document = QJsonDocument::fromJson(response.trimmed(), &error);
	if (error.error != QJsonParseError::NoError || !document.isObject())
	{
		throw std::runtime_error("Control request timed out or service disconnected; received="
			+ std::to_string(response.size()) + ", buffered=" + std::to_string(socket.bytesAvailable()));
	}
	const auto json = document.object();
	if (!json.value("ok").toBool()) { throw std::runtime_error(json.value("error").toString().toStdString()); }
	return json;
}

QJsonObject Request(const QString &command, int timeout, bool idleAllowed)
{
	return RequestBound(command, timeout, idleAllowed, QString());
}

class RECService : public QObject
{
public:
	RECService(const RECConfig &config, const QString &token) : m_config(config), m_token(token)
	{
		m_wall.start();
		m_server.setSocketOptions(QLocalServer::UserAccessOption);
		if (!m_server.listen(ServerName())) { throw std::runtime_error("Recording service is already running"); }
		connect(&m_server, &QLocalServer::newConnection, this, [this] { accept(); });
		connect(&m_timer, &QTimer::timeout, this, [this] { update(); });
		m_timer.start(10);
		m_worker = std::thread([this]
		{
			try { m_report = RecordControlled(m_config, m_control); }
			catch (const winrt::hresult_error &error) { m_error = winrt::to_string(error.message()); }
			catch (const std::exception &error) { m_error = error.what(); }
			catch (...) { m_error = "Unexpected recording failure"; }
			m_done.store(true);
		});
	}
	~RECService()
	{
		m_control.m_stop.store(true);
		if (m_worker.joinable()) { m_worker.join(); }
	}
	bool succeeded() const { return m_done.load() && m_error.empty(); }
private:
	struct RECPending { QPointer<QLocalSocket> m_socket; QString m_command; };
	RECConfig m_config;
	QString m_token;
	QLocalServer m_server;
	QTimer m_timer;
	QElapsedTimer m_wall;
	RECControl m_control;
	std::thread m_worker;
	std::atomic<bool> m_done{false};
	RECReport m_report;
	std::string m_error;
	QList<RECPending> m_pending;
	bool m_exitScheduled = false;
	std::uint64_t m_lastCpuTicks = 0;
	qint64 m_lastCpuWallMs = 0;
	double m_cpuPercent = 0;

	QJsonObject status()
	{
		auto json = Idle();
		const bool done = m_done.load();
		const bool ready = m_control.m_ready.load();
		const auto frames = m_control.m_frames.load();
		const double duration = m_control.m_activeSeconds.load();
		json["state"] = ready && !done ? "recording" : "idle";
		json["ready"] = ready;
		json["done"] = done;
		json["paused"] = m_control.m_paused.load();
		json["duration_sec"] = duration;
		json["frames_written"] = static_cast<double>(frames);
		const double elapsedRecording = m_control.m_elapsedSeconds.load();
		json["avg_fps"] = elapsedRecording > 0 ? frames / elapsedRecording : 0;
		json["pid"] = static_cast<double>(GetCurrentProcessId());
		json["token"] = m_token;
		json["audio"] = QString::fromStdString(m_config.m_audio);
		json["backend"] = "wgc";
		json["output"] = QString::fromStdWString(m_config.m_output.wstring());
		PROCESS_MEMORY_COUNTERS memory{};
		memory.cb = sizeof(memory);
		if (GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof(memory))) { json["mem_mb"] = static_cast<double>(memory.WorkingSetSize) / 1048576; }
		FILETIME created{}, exited{}, kernel{}, user{};
		if (GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user))
		{
			const auto ticks = [](FILETIME value) { return (static_cast<std::uint64_t>(value.dwHighDateTime) << 32) | value.dwLowDateTime; };
			SYSTEM_INFO info{};
			GetSystemInfo(&info);
			const auto currentTicks = ticks(kernel) + ticks(user);
			const auto currentWall = m_wall.elapsed();
			if (currentWall - m_lastCpuWallMs >= 200)
			{
				m_cpuPercent = (currentTicks - m_lastCpuTicks) / 10000.0 / (currentWall - m_lastCpuWallMs)
					/ info.dwNumberOfProcessors * 100;
				m_lastCpuTicks = currentTicks;
				m_lastCpuWallMs = currentWall;
			}
			json["cpu_pct"] = m_cpuPercent;
		}
		if (done)
		{
			if (!m_error.empty()) { json["ok"] = false; json["error"] = QString::fromStdString(m_error); }
			else
			{
				json["avg_fps"] = m_report.m_framesWritten / m_report.m_recordSeconds;
				json["wall_record_sec"] = m_report.m_recordSeconds;
				json["wall_total_sec"] = m_report.m_totalSeconds;
				json["capture_frames"] = static_cast<double>(m_report.m_framesCaptured);
				json["reused_frames"] = static_cast<double>(m_report.m_framesReused);
				json["encoder"] = QString::fromStdString(m_report.m_encoder);
				json["audio_samples"] = static_cast<double>(m_report.m_audioSamples);
				json["audio_peak"] = m_report.m_audioPeak;
				json["stop_reason"] = QString::fromStdString(m_report.m_stopReason);
				json["peak_mem_mb"] = m_report.m_peakMemoryMb;
				json["capture_ms_avg"] = m_report.m_captureMs;
				json["convert_encode_mux_ms_avg"] = m_report.m_encodeMs;
			}
		}
		return json;
	}
	void accept()
	{
		while (auto *socket = m_server.nextPendingConnection())
		{
			connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
			QTimer::singleShot(10000, socket, [socket] { if (!socket->property("pending").toBool()) { socket->disconnectFromServer(); } });
			connect(socket, &QLocalSocket::readyRead, this, [this, socket]
			{
				if (socket->property("pending").toBool()) { socket->readAll(); return; }
				auto bytes = socket->property("request").toByteArray() + socket->readAll();
				if (bytes.size() > 8192) { socket->disconnectFromServer(); return; }
				socket->setProperty("request", bytes);
				if (!bytes.contains('\n')) { return; }
				const auto request = QJsonDocument::fromJson(bytes.trimmed());
				const auto command = request.object().value("command").toString();
				const auto expectedToken = request.object().value("expected_token").toString();
				if (!expectedToken.isEmpty() && expectedToken != m_token)
				{
					Send(socket, {{"ok", false}, {"error", "Recording session token does not match"}}); return;
				}
				if (command == "status") { Send(socket, status()); return; }
				if (command != "stop" && command != "pause" && command != "resume" && command != "wait")
				{
					Send(socket, {{"ok", false}, {"error", "Unknown control command"}}); return;
				}
				if (m_done.load()) { Send(socket, status()); return; }
				if (command == "stop") { m_control.m_stop.store(true); }
				if (command == "pause") { m_control.m_pauseRequested.store(true); }
				if (command == "resume") { m_control.m_pauseRequested.store(false); }
				if (command == "pause" || command == "resume" || command == "stop")
				{
					for (auto pending = m_pending.begin(); pending != m_pending.end();)
					{
						if ((pending->m_command == "pause" || pending->m_command == "resume") && pending->m_command != command)
						{
							Send(pending->m_socket, {{"ok", false}, {"error", "Control request superseded by a newer command"}});
							pending = m_pending.erase(pending);
						}
						else { ++pending; }
					}
				}
				socket->setProperty("pending", true);
				m_pending.append({socket, command});
			});
		}
	}
	void update()
	{
		const bool done = m_done.load();
		for (auto item = m_pending.begin(); item != m_pending.end();)
		{
			const bool acknowledged = (item->m_command == "pause" && m_control.m_paused.load())
				|| (item->m_command == "resume" && !m_control.m_paused.load());
			if (!item->m_socket || done || acknowledged)
			{
				if (item->m_socket) { Send(item->m_socket, status()); }
				item = m_pending.erase(item);
			}
			else { ++item; }
		}
		if (done && !m_exitScheduled)
		{
			m_exitScheduled = true;
			QTimer::singleShot(1000, QCoreApplication::instance(), &QCoreApplication::quit);
		}
	}
};
}

int RunWorker(const RECConfig &config, const QString &token)
{
	QLockFile lock(QDir::temp().filePath(ServerName() + ".lock"));
	lock.setStaleLockTime(0);
	if (!lock.tryLock(0)) { throw std::runtime_error("A recording session is already running"); }
	RECService service(config, token);
	QCoreApplication::exec();
	return service.succeeded() ? 0 : 1;
}

QJsonObject RemoteCommand(const QString &command) { return Request(command, 30000, command == "status"); }
QJsonObject RemoteSessionCommand(const QString &command, const QString &expectedToken)
{
	return RequestBound(command, 30000, false, expectedToken);
}

QJsonObject StartRemote(const RECConfig &config, bool wait)
{
	QElapsedTimer previousExit;
	previousExit.start();
	while (true)
	{
		const auto previous = Request("status", 1000, true);
		if (!previous.contains("token")) { break; }
		if (!previous.value("done").toBool() || previousExit.elapsed() > 3000)
		{
			throw std::runtime_error("A recording session is already running");
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
	}
	const auto token = QUuid::createUuid().toString(QUuid::WithoutBraces);
	QStringList arguments{"--worker", "--session-token", token, "--output", QString::fromStdWString(config.m_output.wstring()),
		"--res", QString::number(config.m_width) + "x" + QString::number(config.m_height), "--fps", QString::number(config.m_fps),
		"--bitrate", QString::number(config.m_bitrateKbps), "--audio", QString::fromStdString(config.m_audio)};
	if (config.m_windowHandle) { arguments << "--window-handle" << QString::number(config.m_windowHandle); }
	if (!config.m_overlayState.empty()) { arguments << "--overlay-state" << QString::fromStdWString(config.m_overlayState.wstring()); }
	if (config.m_regionWidth) { arguments << "--region" << QString("%1,%2,%3,%4").arg(config.m_regionX).arg(config.m_regionY).arg(config.m_regionWidth).arg(config.m_regionHeight); }
	if (wait) { arguments << "--record" << "--duration" << QString::number(config.m_durationSeconds); }
	else { arguments << "--start"; }
	QProcess process;
	process.setProgram(QCoreApplication::applicationFilePath());
	process.setArguments(arguments);
	process.setWorkingDirectory(QDir::currentPath());
	process.setStandardOutputFile(QProcess::nullDevice());
	process.setStandardErrorFile(QDir::temp().filePath("wpsrecorder-" + token + ".log"));
	// Detached children must not keep the caller's redirected stdout/stderr pipes alive.
	for (const auto stream : {STD_INPUT_HANDLE, STD_OUTPUT_HANDLE, STD_ERROR_HANDLE})
	{
		const HANDLE handle = GetStdHandle(stream);
		if (handle && handle != INVALID_HANDLE_VALUE) { SetHandleInformation(handle, HANDLE_FLAG_INHERIT, 0); }
	}
	qint64 workerPid = 0;
	if (!process.startDetached(&workerPid)) { throw std::runtime_error("Cannot launch recording worker"); }
	struct RECStartupGuard
	{
		HANDLE m_process;
		bool m_keep = false;
		~RECStartupGuard()
		{
			if (m_process)
			{
				if (!m_keep) { TerminateProcess(m_process, 1); WaitForSingleObject(m_process, 3000); }
				CloseHandle(m_process);
			}
		}
	} guard{OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, static_cast<DWORD>(workerPid))};
	if (!guard.m_process) { throw std::runtime_error("Cannot monitor recording worker"); }
	QElapsedTimer timer;
	timer.start();
	while (timer.elapsed() < 15000)
	{
		const auto status = Request("status", 1000, true);
		if (status.contains("token"))
		{
			if (status.value("token").toString() != token) { throw std::runtime_error("Another client started a recording first"); }
			if (status.value("ready").toBool())
			{
				const auto response = wait ? Request("wait", 86400000, false) : status;
				guard.m_keep = true;
				return response;
			}
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
	}
	throw std::runtime_error("Worker startup timed out; check the wpsrecorder log in the temporary directory");
}
}
