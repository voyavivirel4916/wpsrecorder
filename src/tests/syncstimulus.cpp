// syncstimulus.cpp: Continuous WASAPI renderer and device-clock driven flashes. Created 2026-12-02.
#include <cmath>
#include <iostream>
#include <QApplication>
#include <QLabel>
#include <QShortcut>
#include <QTimer>
#include <QVBoxLayout>
#include <Windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <winrt/base.h>

namespace
{
class RECRenderer
{
public:
	~RECRenderer() { if (m_started) { m_client->Stop(); } }
	void open()
	{
		auto enumerator = winrt::create_instance<IMMDeviceEnumerator>(__uuidof(MMDeviceEnumerator));
		winrt::com_ptr<IMMDevice> device;
		winrt::check_hresult(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, device.put()));
		winrt::check_hresult(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, m_client.put_void()));
		WAVEFORMATEX format{};
		format.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
		format.nChannels = 2;
		format.nSamplesPerSec = 48000;
		format.wBitsPerSample = 32;
		format.nBlockAlign = 8;
		format.nAvgBytesPerSec = 384000;
		winrt::check_hresult(m_client->Initialize(AUDCLNT_SHAREMODE_SHARED,
			AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, 1000000, 0, &format, nullptr));
		winrt::check_hresult(m_client->GetBufferSize(&m_capacity));
		winrt::check_hresult(m_client->GetService(__uuidof(IAudioRenderClient), m_render.put_void()));
		winrt::check_hresult(m_client->GetService(__uuidof(IAudioClock), m_clock.put_void()));
		winrt::check_hresult(m_clock->GetFrequency(&m_frequency));
		fill();
		winrt::check_hresult(m_client->Start());
		m_started = true;
	}
	void fill()
	{
		UINT32 padding = 0;
		winrt::check_hresult(m_client->GetCurrentPadding(&padding));
		const UINT32 available = m_capacity - padding;
		if (!available) { return; }
		BYTE *bytes = nullptr;
		winrt::check_hresult(m_render->GetBuffer(available, &bytes));
		// Shared-mode float PCM buffer supplied by WASAPI.
		auto *samples = reinterpret_cast<float *>(bytes);
		for (UINT32 sample = 0; sample < available; ++sample)
		{
			const double seconds = static_cast<double>(m_written + sample) / 48000;
			const double phase = seconds >= 3 ? std::fmod(seconds - 3, 5) : 5;
			const float value = phase < .1 ? static_cast<float>(.3 * std::sin((m_written + sample) * 6.283185307179586 * 1000 / 48000)) : 0;
			samples[sample * 2] = samples[sample * 2 + 1] = value;
		}
		winrt::check_hresult(m_render->ReleaseBuffer(available, 0));
		m_written += available;
	}
	double seconds()
	{
		UINT64 position = 0, qpc = 0;
		winrt::check_hresult(m_clock->GetPosition(&position, &qpc));
		return static_cast<double>(position) / m_frequency;
	}
private:
	winrt::com_ptr<IAudioClient> m_client;
	winrt::com_ptr<IAudioRenderClient> m_render;
	winrt::com_ptr<IAudioClock> m_clock;
	UINT32 m_capacity = 0;
	UINT64 m_frequency = 0;
	std::uint64_t m_written = 0;
	bool m_started = false;
};
}
int main(int argc, char **argv)
{
	QApplication app(argc, argv);
	try
	{
		// QApplication initializes this GUI thread as STA on Windows.
		winrt::init_apartment(winrt::apartment_type::single_threaded);
		struct RECApartment { ~RECApartment() { winrt::uninit_apartment(); } } apartment;
		RECRenderer renderer;
		renderer.open();
		QWidget window;
		window.setWindowTitle("Recorder synchronization fixture");
		auto *layout = new QVBoxLayout(&window);
		auto *label = new QLabel("A/V sync check\nContinuous device clock\nEscape: cancel");
		label->setAlignment(Qt::AlignCenter);
		label->setStyleSheet("font:26px Arial;background:transparent;");
		layout->addWidget(label);
		window.setStyleSheet("background:#101820;color:white;");
		if (app.arguments().contains("--windowed")) { window.resize(960, 540); window.show(); }
		else { window.showFullScreen(); }
		std::cout << "READY" << std::endl;
		auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), &window);
		QObject::connect(escape, &QShortcut::activated, &app, &QApplication::quit);
		QTimer timer;
		bool white = false;
		bool failed = false;
		QObject::connect(&timer, &QTimer::timeout, &app, [&]
		{
			try
			{
				renderer.fill();
				const double seconds = renderer.seconds();
				const bool nextWhite = seconds >= 3 && std::fmod(seconds - 3, 5) < .3;
				if (white != nextWhite)
				{
					white = nextWhite;
					window.setStyleSheet(white ? "background:white;color:black;" : "background:#101820;color:white;");
				}
			}
			catch (...) { failed = true; app.quit(); }
		});
		timer.start(5);
		const int result = app.exec();
		return failed ? 1 : result;
	}
	catch (const winrt::hresult_error &error) { std::cerr << winrt::to_string(error.message()) << '\n'; return 1; }
}
