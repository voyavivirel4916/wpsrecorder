// session.cpp: Bounded latest-frame mailbox and monotonic scheduling. Created 2026-12-02.
#include "session.h"

#include <atomic>
#include <algorithm>
#include <cmath>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <Windows.h>
#include <psapi.h>
#include <mmsystem.h>
#include <winrt/base.h>
#include "capture/screencapture.h"
#include "audio/audiocapture.h"
#include "encoding/videowriter.h"
#include "overlay/compositor.h"

namespace rec
{
namespace
{
class RECTimerResolution
{
public:
	RECTimerResolution() : m_enabled(timeBeginPeriod(1) == TIMERR_NOERROR) {}
	~RECTimerResolution() { if (m_enabled) { timeEndPeriod(1); } }
	RECTimerResolution(const RECTimerResolution &) = delete;
	RECTimerResolution &operator=(const RECTimerResolution &) = delete;
private:
	bool m_enabled;
};

struct RECMailbox
{
	std::mutex m_mutex;
	std::condition_variable m_ready;
	std::shared_ptr<RECFrame> m_latest;
	std::exception_ptr m_error;
	std::atomic<bool> m_stop{false};
	std::uint64_t m_captured = 0;
	std::uint64_t m_overwritten = 0;
	bool m_consumed = true;
	std::string m_endReason;
	double m_captureMs = 0;
};

void Capture(RECMailbox &mailbox, const RECConfig &config)
{
	try
	{
		RECScreenCapture capture;
		capture.open(config);
		while (!mailbox.m_stop.load())
		{
			const auto started = std::chrono::steady_clock::now();
			auto frame = capture.next();
			if (!capture.endReason().empty())
			{
				std::lock_guard<std::mutex> lock(mailbox.m_mutex);
				mailbox.m_endReason = capture.endReason();
				mailbox.m_ready.notify_one();
				break;
			}
			if (frame)
			{
				const double elapsed = std::chrono::duration<double, std::milli>(
					std::chrono::steady_clock::now() - started).count();
				std::lock_guard<std::mutex> lock(mailbox.m_mutex);
				if (!mailbox.m_consumed) { ++mailbox.m_overwritten; }
				mailbox.m_latest = std::move(frame);
				mailbox.m_consumed = false;
				++mailbox.m_captured;
				mailbox.m_captureMs += elapsed;
				mailbox.m_ready.notify_one();
			}
			// Poll more often than the output cadence to avoid repeatedly missing pool arrivals.
			std::this_thread::sleep_until(started + std::chrono::microseconds(1000000 / (config.m_fps * 2)));
		}
	}
	catch (const winrt::hresult_error &error)
	{
		std::lock_guard<std::mutex> lock(mailbox.m_mutex);
		mailbox.m_error = std::make_exception_ptr(std::runtime_error(winrt::to_string(error.message())));
		mailbox.m_ready.notify_one();
	}
	catch (...)
	{
		std::lock_guard<std::mutex> lock(mailbox.m_mutex);
		mailbox.m_error = std::current_exception();
		mailbox.m_ready.notify_one();
	}
}

class RECWorkerGuard
{
public:
	explicit RECWorkerGuard(RECMailbox &mailbox, const RECConfig &config)
		: m_mailbox(mailbox), m_thread(Capture, std::ref(mailbox), config) {}
	~RECWorkerGuard() { stop(); }
	RECWorkerGuard(const RECWorkerGuard &) = delete;
	RECWorkerGuard &operator=(const RECWorkerGuard &) = delete;
	void stop()
	{
		m_mailbox.m_stop.store(true);
		if (m_thread.joinable()) { m_thread.join(); }
	}
private:
	RECMailbox &m_mailbox;
	std::thread m_thread;
};
}

RECReport RecordControlled(const RECConfig &config, RECControl &control)
{
	if (config.m_width < 64 || config.m_width > 3840 || config.m_height < 64 || config.m_height > 2160
		|| config.m_width % 2 || config.m_height % 2 || config.m_fps < 1 || config.m_fps > 60
		|| config.m_durationSeconds < 0 || config.m_durationSeconds > 3600
		|| config.m_bitrateKbps < 100 || config.m_bitrateKbps > 100000 || config.m_output.empty())
	{
		throw std::runtime_error("Recording configuration is outside supported bounds");
	}
	RECTimerResolution timerResolution;
	RECCompositor compositor(QString::fromStdWString(config.m_overlayState.wstring()));
	const auto totalStart = std::chrono::steady_clock::now();
	auto temporary = config.m_output;
	temporary += L".part";
	if (std::filesystem::exists(config.m_output) || std::filesystem::exists(temporary))
	{
		throw std::runtime_error("Output or temporary file already exists");
	}
	// Exclusive reservation prevents a second recorder from claiming this output.
	HANDLE reservation = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (reservation == INVALID_HANDLE_VALUE) { throw std::runtime_error("Cannot reserve output temporary file"); }
	CloseHandle(reservation);
	RECMailbox mailbox;
	RECWorkerGuard worker(mailbox, config);
	{
		std::unique_lock<std::mutex> lock(mailbox.m_mutex);
		if (!mailbox.m_ready.wait_for(lock, std::chrono::seconds(10), [&] { return mailbox.m_latest || mailbox.m_error || !mailbox.m_endReason.empty(); }))
		{
			throw std::runtime_error("No screen frame received within 10 seconds");
		}
		if (mailbox.m_error) { std::rethrow_exception(mailbox.m_error); }
		if (!mailbox.m_latest) { throw std::runtime_error("Capture target ended before the first frame"); }
	}
	RECVideoWriter writer;
	writer.open(config, temporary);
	std::unique_ptr<RECAudioCapture> audio;
	const auto startAudio = [&]
	{
		if (config.m_audio != "none")
		{
			audio = std::make_unique<RECAudioCapture>();
			audio->open(config.m_audio);
			audio->start();
		}
	};
	startAudio();
	RECReport report;
	report.m_encoder = writer.encoderName();
	const auto writeAudioUntil = [&](std::int64_t limit)
	{
		auto samples = audio->readUntil(limit);
		for (const auto sample : samples) { report.m_audioPeak = std::max(report.m_audioPeak, static_cast<double>(std::abs(sample))); }
		report.m_audioSamples += samples.size() / 2;
		writer.writeAudio(samples);
	};
	auto segmentStart = std::chrono::steady_clock::now();
	std::int64_t segmentFirstFrame = 0;
	std::int64_t index = 0;
	std::uint64_t previousSequence = 0;
	const auto frameCount = static_cast<std::int64_t>(config.m_fps) * config.m_durationSeconds;
	const auto finishSegment = [&]
	{
		const auto count = index - segmentFirstFrame;
		const auto end = segmentStart + std::chrono::microseconds(count * 1000000 / config.m_fps);
		std::this_thread::sleep_until(end);
		report.m_recordSeconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - segmentStart).count();
		if (audio)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
			writeAudioUntil(count * 48000 / config.m_fps);
			audio.reset();
		}
	};
	bool segmentOpen = true;
	while ((!config.m_durationSeconds || index < frameCount) && !control.m_stop.load())
	{
		if (control.m_pauseRequested.load())
		{
			finishSegment();
			segmentOpen = false;
			control.m_paused.store(true);
			while (control.m_pauseRequested.load() && !control.m_stop.load())
			{
				{
					std::lock_guard<std::mutex> lock(mailbox.m_mutex);
					if (mailbox.m_error) { std::rethrow_exception(mailbox.m_error); }
					if (!mailbox.m_endReason.empty()) { control.m_stop.store(true); }
				}
				std::this_thread::sleep_for(std::chrono::milliseconds(5));
			}
			if (control.m_stop.load()) { break; }
			startAudio();
			segmentStart = std::chrono::steady_clock::now();
			segmentFirstFrame = index;
			segmentOpen = true;
			control.m_paused.store(false);
		}
		const auto deadline = segmentStart + std::chrono::microseconds((index - segmentFirstFrame) * 1000000 / config.m_fps);
		// Short waits allow stop/pause to take effect at low output FPS too.
		while (std::chrono::steady_clock::now() < deadline && !control.m_stop.load() && !control.m_pauseRequested.load())
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(2));
		}
		if (control.m_stop.load() || control.m_pauseRequested.load()) { continue; }
		if (std::chrono::steady_clock::now() - deadline > std::chrono::seconds(1))
		{
			throw std::runtime_error("Encoder is over one second behind real time; reduce resolution or FPS");
		}
		std::shared_ptr<RECFrame> frame;
		{
			std::lock_guard<std::mutex> lock(mailbox.m_mutex);
			if (mailbox.m_error) { std::rethrow_exception(mailbox.m_error); }
			if (!mailbox.m_endReason.empty()) { break; }
			frame = mailbox.m_latest;
			mailbox.m_consumed = true;
		}
		if (frame->m_sequence == previousSequence) { ++report.m_framesReused; }
		previousSequence = frame->m_sequence;
		const auto encodeStart = std::chrono::steady_clock::now();
		if (compositor.isActive())
		{
			// Mailbox frames may be reused by the capture and encoder threads; effects own their copy.
			auto composed = *frame;
			compositor.apply(composed);
			writer.write(composed, index);
		}
		else { writer.write(*frame, index); }
		if (audio) { writeAudioUntil(std::max<std::int64_t>(0, (index - segmentFirstFrame) * 48000 / config.m_fps - 4800)); }
		report.m_encodeMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - encodeStart).count();
		++index;
		++report.m_framesWritten;
		control.m_frames.store(report.m_framesWritten);
		control.m_activeSeconds.store(static_cast<double>(index) / config.m_fps);
		control.m_elapsedSeconds.store(report.m_recordSeconds + std::chrono::duration<double>(
			std::chrono::steady_clock::now() - segmentStart).count());
		control.m_ready.store(true);
	}
	if (segmentOpen) { finishSegment(); }
	if (!index) { throw std::runtime_error("Recording stopped before the first frame"); }
	worker.stop();
	if (mailbox.m_error) { std::rethrow_exception(mailbox.m_error); }
	writer.finish();
	std::filesystem::rename(temporary, config.m_output);
	report.m_stopReason = mailbox.m_endReason;
	report.m_framesCaptured = mailbox.m_captured;
	report.m_framesOverwritten = mailbox.m_overwritten;
	report.m_captureMs = mailbox.m_captured ? mailbox.m_captureMs / mailbox.m_captured : 0;
	report.m_encodeMs /= report.m_framesWritten;
	control.m_paused.store(false);
	report.m_totalSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - totalStart).count();
	PROCESS_MEMORY_COUNTERS memory{};
	memory.cb = sizeof(memory);
	if (GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof(memory)))
	{
		report.m_peakMemoryMb = static_cast<double>(memory.PeakWorkingSetSize) / (1024 * 1024);
	}
	return report;
}
RECReport Record(const RECConfig &config)
{
	RECControl control;
	return RecordControlled(config, control);
}
}
