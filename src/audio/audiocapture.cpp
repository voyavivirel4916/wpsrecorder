// audiocapture.cpp: Native capture at 48kHz stereo float with QPC alignment. Created 2026-12-02.
#include "audiocapture.h"
#include <algorithm>
#include <cstring>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <chrono>
#include <iostream>
#include <map>
#include <stdexcept>
#include <Windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <winrt/base.h>

namespace rec
{
namespace
{
std::int64_t Qpc100ns()
{
	LARGE_INTEGER value{}, frequency{};
	QueryPerformanceCounter(&value);
	QueryPerformanceFrequency(&frequency);
	return static_cast<std::int64_t>(static_cast<long double>(value.QuadPart) * 10000000 / frequency.QuadPart);
}

struct RECSource
{
	winrt::com_ptr<IAudioClient> m_client;
	winrt::com_ptr<IAudioCaptureClient> m_capture;
	std::map<std::int64_t, std::vector<float>> m_packets;
	bool m_started = false;
	bool m_received = false;
	~RECSource() { if (m_started) { m_client->Stop(); } }
	void open(bool system)
	{
		auto enumerator = winrt::create_instance<IMMDeviceEnumerator>(__uuidof(MMDeviceEnumerator));
		winrt::com_ptr<IMMDevice> device;
		winrt::check_hresult(enumerator->GetDefaultAudioEndpoint(system ? eRender : eCapture, eConsole, device.put()));
		winrt::check_hresult(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, m_client.put_void()));
		WAVEFORMATEX format{};
		format.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
		format.nChannels = 2;
		format.nSamplesPerSec = 48000;
		format.wBitsPerSample = 32;
		format.nBlockAlign = 8;
		format.nAvgBytesPerSec = 48000 * 8;
		const DWORD flags = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY
			| (system ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0);
		winrt::check_hresult(m_client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 2000000, 0, &format, nullptr));
		winrt::check_hresult(m_client->GetService(__uuidof(IAudioCaptureClient), m_capture.put_void()));
	}
	void poll(std::int64_t epoch)
	{
		UINT32 pending = 0;
		winrt::check_hresult(m_capture->GetNextPacketSize(&pending));
		while (pending)
		{
			BYTE *data = nullptr;
			UINT32 frames = 0;
			DWORD flags = 0;
			UINT64 position = 0, timestamp = 0;
			winrt::check_hresult(m_capture->GetBuffer(&data, &frames, &flags, &position, &timestamp));
			try
			{
				if (flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR) { throw std::runtime_error("Audio device returned an invalid timestamp"); }
				if (m_received && (flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY))
				{
					std::cerr << "Audio device discontinuity detected; missing intervals are filled with silence\n";
				}
				m_received = true;
				const auto begin = static_cast<std::int64_t>((static_cast<std::int64_t>(timestamp) - epoch) * 48000 / 10000000);
				std::vector<float> samples(static_cast<std::size_t>(frames) * 2, 0);
				if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT)) { std::memcpy(samples.data(), data, samples.size() * sizeof(float)); }
				m_packets[begin] = std::move(samples);
				if (m_packets.size() > 1000) { throw std::runtime_error("Audio queue exceeded bounded packet capacity"); }
			}
			catch (...) { m_capture->ReleaseBuffer(frames); throw; }
			winrt::check_hresult(m_capture->ReleaseBuffer(frames));
			winrt::check_hresult(m_capture->GetNextPacketSize(&pending));
		}
	}
	void mix(std::int64_t begin, std::int64_t end, float gain, std::vector<float> &output)
	{
		for (const auto &packet : m_packets)
		{
			const auto packetEnd = packet.first + static_cast<std::int64_t>(packet.second.size() / 2);
			for (auto sample = std::max(begin, packet.first); sample < std::min(end, packetEnd); ++sample)
			{
				for (int channel = 0; channel < 2; ++channel)
				{
					output[static_cast<std::size_t>(sample - begin) * 2 + channel] +=
						packet.second[static_cast<std::size_t>(sample - packet.first) * 2 + channel] * gain;
				}
			}
		}
		for (auto packet = m_packets.begin(); packet != m_packets.end();)
		{
			if (packet->first + static_cast<std::int64_t>(packet->second.size() / 2) <= end) { packet = m_packets.erase(packet); }
			else { ++packet; }
		}
	}
};
}

struct RECAudioCapture::RECImpl
{
	std::unique_ptr<RECSource> m_mic;
	std::unique_ptr<RECSource> m_system;
	std::int64_t m_epoch = 0;
	std::int64_t m_next = 0;
	std::mutex m_mutex;
	std::condition_variable m_changed;
	std::atomic<bool> m_stop{false};
	bool m_ready = false;
	bool m_startRequested = false;
	bool m_started = false;
	std::exception_ptr m_error;
	std::thread m_thread;
	~RECImpl()
	{
		m_stop.store(true);
		m_changed.notify_all();
		if (m_thread.joinable()) { m_thread.join(); }
	}
	void run(const std::string &mode)
	{
		bool apartment = false;
		try
		{
			winrt::init_apartment(winrt::apartment_type::multi_threaded);
			apartment = true;
			if (mode == "mic" || mode == "mix") { m_mic = std::make_unique<RECSource>(); m_mic->open(false); }
			if (mode == "system" || mode == "mix") { m_system = std::make_unique<RECSource>(); m_system->open(true); }
			{
				std::unique_lock<std::mutex> lock(m_mutex);
				m_ready = true;
				m_changed.notify_all();
				m_changed.wait(lock, [&] { return m_startRequested || m_stop.load(); });
				if (!m_stop.load())
				{
					for (auto *source : {m_mic.get(), m_system.get()})
					{
						if (source) { winrt::check_hresult(source->m_client->Start()); source->m_started = true; }
					}
					m_epoch = Qpc100ns();
					m_started = true;
					m_changed.notify_all();
				}
			}
			while (!m_stop.load())
			{
				{
					std::lock_guard<std::mutex> lock(m_mutex);
					for (auto *source : {m_mic.get(), m_system.get()}) { if (source) { source->poll(m_epoch); } }
				}
				std::this_thread::sleep_for(std::chrono::milliseconds(5));
			}
		}
		catch (const winrt::hresult_error &error)
		{
			std::lock_guard<std::mutex> lock(m_mutex);
			m_error = std::make_exception_ptr(std::runtime_error(winrt::to_string(error.message())));
			m_changed.notify_all();
		}
		catch (...)
		{
			std::lock_guard<std::mutex> lock(m_mutex);
			m_error = std::current_exception();
			m_changed.notify_all();
		}
		{
			std::lock_guard<std::mutex> lock(m_mutex);
			m_mic.reset();
			m_system.reset();
		}
		if (apartment) { winrt::uninit_apartment(); }
	}
};
RECAudioCapture::RECAudioCapture() : m_impl(std::make_unique<RECImpl>()) {}
RECAudioCapture::~RECAudioCapture() = default;
void RECAudioCapture::open(const std::string &mode)
{
	if (mode != "mic" && mode != "system" && mode != "mix") { throw std::runtime_error("Invalid audio capture mode"); }
	m_impl->m_thread = std::thread([this, mode] { m_impl->run(mode); });
	std::unique_lock<std::mutex> lock(m_impl->m_mutex);
	if (!m_impl->m_changed.wait_for(lock, std::chrono::seconds(10), [&] { return m_impl->m_ready || m_impl->m_error; }))
	{
		throw std::runtime_error("Audio initialization timed out");
	}
	if (m_impl->m_error) { std::rethrow_exception(m_impl->m_error); }
}
void RECAudioCapture::start()
{
	std::unique_lock<std::mutex> lock(m_impl->m_mutex);
	m_impl->m_startRequested = true;
	m_impl->m_changed.notify_all();
	m_impl->m_changed.wait(lock, [&] { return m_impl->m_started || m_impl->m_error; });
	if (m_impl->m_error) { std::rethrow_exception(m_impl->m_error); }
}
std::vector<float> RECAudioCapture::readUntil(std::int64_t sampleLimit)
{
	std::lock_guard<std::mutex> lock(m_impl->m_mutex);
	if (m_impl->m_error) { std::rethrow_exception(m_impl->m_error); }
	if (sampleLimit < m_impl->m_next || sampleLimit - m_impl->m_next > 96000) { throw std::runtime_error("Invalid audio read interval"); }
	std::vector<float> output(static_cast<std::size_t>(sampleLimit - m_impl->m_next) * 2, 0);
	const float gain = m_impl->m_mic && m_impl->m_system ? 0.5F : 1.0F;
	for (auto *source : {m_impl->m_mic.get(), m_impl->m_system.get()})
	{
		if (source) { source->mix(m_impl->m_next, sampleLimit, gain, output); }
	}
	for (auto &sample : output) { sample = std::clamp(sample, -1.0F, 1.0F); }
	m_impl->m_next = sampleLimit;
	return output;
}
}
