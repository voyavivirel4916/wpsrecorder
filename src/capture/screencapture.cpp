// screencapture.cpp: WGC, GPU staging copy and owned BGRA rows. Created 2026-12-02.
#include "screencapture.h"

#include <cstring>
#include <atomic>
#include <mutex>
#include <stdexcept>
#include <d3d11.h>
#include <dxgi.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

namespace rec
{
namespace
{
void PinCaptureRuntime()
{
	static std::once_flag s_pinned;
	std::call_once(s_pinned, []
	{
		// WGC can finish private callbacks after Close/RoUninitialize (Win32CaptureSample issue 99).
		// Keep only the system code module resident until process exit; capture resources still close normally.
		const HMODULE module = LoadLibraryExW(L"GraphicsCapture.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
		if (!module) { throw std::runtime_error("Cannot load Windows capture runtime"); }
		HMODULE pinned = nullptr;
		// FROM_ADDRESS interprets this slot as a module address, not a text string.
		const BOOL success = GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
			reinterpret_cast<LPCWSTR>(module), &pinned);
		FreeLibrary(module);
		if (!success) { throw std::runtime_error("Cannot retain Windows capture runtime"); }
	});
}
}

struct RECScreenCapture::RECImpl
{
	winrt::com_ptr<ID3D11Device> m_device;
	winrt::com_ptr<ID3D11DeviceContext> m_context;
	winrt::com_ptr<ID3D11Texture2D> m_staging;
	winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice m_graphicsDevice{nullptr};
	winrt::Windows::Graphics::Capture::GraphicsCaptureItem m_item{nullptr};
	winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool m_pool{nullptr};
	winrt::Windows::Graphics::Capture::GraphicsCaptureSession m_session{nullptr};
	std::uint64_t m_sequence = 0;
	int m_width = 0;
	int m_height = 0;
	bool m_apartment = false;
	std::shared_ptr<std::atomic<bool>> m_closed = std::make_shared<std::atomic<bool>>(false);
	winrt::event_token m_closedToken{};
	bool m_closedRegistered = false;
	HWND m_window = nullptr;
	DWORD m_windowPid = 0;
	RECConfig m_config;
	RECT m_monitorBounds{};
	std::string m_endReason;
	~RECImpl()
	{
		if (m_item && m_closedRegistered) { m_item.Closed(m_closedToken); }
		try { if (m_session) { m_session.Close(); } } catch (...) {}
		try { if (m_pool) { m_pool.Close(); } } catch (...) {}
		m_session = nullptr;
		m_pool = nullptr;
		m_item = nullptr;
		m_staging = nullptr;
		m_graphicsDevice = nullptr;
		m_context = nullptr;
		m_device = nullptr;
		if (m_apartment) { winrt::uninit_apartment(); }
	}
};

RECScreenCapture::RECScreenCapture() : m_impl(std::make_unique<RECImpl>()) {}
RECScreenCapture::~RECScreenCapture() = default;

void RECScreenCapture::open() { open(RECConfig{}); }

void RECScreenCapture::open(const RECConfig &config)
{
	PinCaptureRuntime();
	m_impl->m_config = config;
	if (config.m_windowHandle && config.m_regionWidth) { throw std::runtime_error("Choose either a window or a region"); }
	winrt::init_apartment(winrt::apartment_type::multi_threaded);
	m_impl->m_apartment = true;
	if (!winrt::Windows::Graphics::Capture::GraphicsCaptureSession::IsSupported())
	{
		throw std::runtime_error("Windows Graphics Capture is unavailable on this desktop");
	}
	winrt::check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
		D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
		m_impl->m_device.put(), nullptr, m_impl->m_context.put()));
	auto dxgi = m_impl->m_device.as<IDXGIDevice>();
	winrt::com_ptr<IInspectable> inspectable;
	winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(dxgi.get(), inspectable.put()));
	auto device = inspectable.as<winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice>();
	m_impl->m_graphicsDevice = device;
	auto factory = winrt::get_activation_factory<winrt::Windows::Graphics::Capture::GraphicsCaptureItem,
		IGraphicsCaptureItemInterop>();
	if (config.m_windowHandle)
	{
		m_impl->m_window = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(config.m_windowHandle));
		if (!IsWindow(m_impl->m_window) || IsIconic(m_impl->m_window))
		{
			throw std::runtime_error("Selected window is closed or minimized");
		}
		GetWindowThreadProcessId(m_impl->m_window, &m_impl->m_windowPid);
		winrt::check_hresult(factory->CreateForWindow(m_impl->m_window,
			winrt::guid_of<winrt::Windows::Graphics::Capture::GraphicsCaptureItem>(), winrt::put_abi(m_impl->m_item)));
	}
	else
	{
		HMONITOR monitor = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
		if (config.m_regionWidth)
		{
			if (config.m_regionWidth < 2 || config.m_regionHeight < 2 || config.m_regionWidth > 16384 || config.m_regionHeight > 16384
				|| config.m_regionX < -100000 || config.m_regionX > 100000 || config.m_regionY < -100000 || config.m_regionY > 100000)
			{
				throw std::runtime_error("Invalid physical-pixel capture region");
			}
			RECT region{config.m_regionX, config.m_regionY, config.m_regionX + config.m_regionWidth, config.m_regionY + config.m_regionHeight};
			monitor = MonitorFromRect(&region, MONITOR_DEFAULTTONULL);
		}
		MONITORINFO info{};
		info.cbSize = sizeof(info);
		if (!monitor || !GetMonitorInfoW(monitor, &info)) { throw std::runtime_error("Capture region is outside a monitor"); }
		m_impl->m_monitorBounds = info.rcMonitor;
		if (config.m_regionWidth && (config.m_regionX < info.rcMonitor.left || config.m_regionY < info.rcMonitor.top
			|| config.m_regionX + config.m_regionWidth > info.rcMonitor.right || config.m_regionY + config.m_regionHeight > info.rcMonitor.bottom))
		{
			throw std::runtime_error("Capture region must fit within one monitor");
		}
		winrt::check_hresult(factory->CreateForMonitor(monitor,
			winrt::guid_of<winrt::Windows::Graphics::Capture::GraphicsCaptureItem>(), winrt::put_abi(m_impl->m_item)));
	}
	const auto closed = m_impl->m_closed;
	m_impl->m_closedToken = m_impl->m_item.Closed([closed](auto const &, auto const &) { closed->store(true); });
	m_impl->m_closedRegistered = true;
	const auto size = m_impl->m_item.Size();
	if (size.Width <= 0 || size.Height <= 0) { throw std::runtime_error("Invalid capture target size"); }
	m_impl->m_width = size.Width;
	m_impl->m_height = size.Height;
	m_impl->m_pool = winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool::CreateFreeThreaded(
		device, winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized, 3, size);
	m_impl->m_session = m_impl->m_pool.CreateCaptureSession(m_impl->m_item);
	m_impl->m_session.StartCapture();
}

std::shared_ptr<RECFrame> RECScreenCapture::next()
{
	DWORD currentPid = 0;
	if (m_impl->m_window) { GetWindowThreadProcessId(m_impl->m_window, &currentPid); }
	if (m_impl->m_closed->load() || (m_impl->m_window && (!IsWindow(m_impl->m_window) || currentPid != m_impl->m_windowPid)))
	{
		m_impl->m_endReason = m_impl->m_window ? "window_closed" : "display_disconnected";
		return nullptr;
	}
	if (m_impl->m_window && IsIconic(m_impl->m_window)) { m_impl->m_endReason = "window_minimized"; return nullptr; }
	auto frame = m_impl->m_pool.TryGetNextFrame();
	if (!frame) { return nullptr; }
	// Drain stale pool entries before reading pixels; never grow a CPU-side queue.
	while (auto newer = m_impl->m_pool.TryGetNextFrame()) { frame.Close(); frame = std::move(newer); }
	const auto size = frame.ContentSize();
	if (size.Width != m_impl->m_width || size.Height != m_impl->m_height)
	{
		if (!m_impl->m_window || size.Width <= 0 || size.Height <= 0 || size.Width > 8192 || size.Height > 8192)
		{
			throw std::runtime_error("Capture target size changed outside supported bounds");
		}
		frame.Close();
		m_impl->m_width = size.Width;
		m_impl->m_height = size.Height;
		m_impl->m_staging = nullptr;
		m_impl->m_pool.Recreate(m_impl->m_graphicsDevice,
			winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized, 3, size);
		return nullptr;
	}
	auto access = frame.Surface().as<Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
	winrt::com_ptr<ID3D11Texture2D> texture;
	winrt::check_hresult(access->GetInterface(__uuidof(ID3D11Texture2D), texture.put_void()));
	D3D11_TEXTURE2D_DESC description{};
	texture->GetDesc(&description);
	if (size.Width <= 0 || size.Height <= 0 || static_cast<UINT>(size.Width) > description.Width
		|| static_cast<UINT>(size.Height) > description.Height)
	{
		if (m_impl->m_window && size.Width > 0 && size.Height > 0)
		{
			// WGC may briefly return the previous allocation during a window growth transition.
			frame.Close();
			m_impl->m_staging = nullptr;
			m_impl->m_pool.Recreate(m_impl->m_graphicsDevice,
				winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized, 3, size);
			return nullptr;
		}
		throw std::runtime_error("Capture content " + std::to_string(size.Width) + "x" + std::to_string(size.Height)
			+ " is outside texture " + std::to_string(description.Width) + "x" + std::to_string(description.Height));
	}
	if (m_impl->m_staging && m_impl->m_window)
	{
		D3D11_TEXTURE2D_DESC previous{};
		m_impl->m_staging->GetDesc(&previous);
		if (description.Width != previous.Width || description.Height != previous.Height)
		{
			m_impl->m_staging = nullptr;
		}
	}
	if (!m_impl->m_staging)
	{
		description.Usage = D3D11_USAGE_STAGING;
		description.BindFlags = 0;
		description.MiscFlags = 0;
		description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		winrt::check_hresult(m_impl->m_device->CreateTexture2D(&description, nullptr, m_impl->m_staging.put()));
	}
	D3D11_TEXTURE2D_DESC stagingDescription{};
	m_impl->m_staging->GetDesc(&stagingDescription);
	if (description.Width != stagingDescription.Width || description.Height != stagingDescription.Height)
	{
		throw std::runtime_error("Capture surface resized; restart recording");
	}
	m_impl->m_context->CopyResource(m_impl->m_staging.get(), texture.get());
	D3D11_MAPPED_SUBRESOURCE mapped{};
	winrt::check_hresult(m_impl->m_context->Map(m_impl->m_staging.get(), 0, D3D11_MAP_READ, 0, &mapped));
	bool mappedActive = true;
	try
	{
		if (mapped.RowPitch < static_cast<UINT>(size.Width) * 4)
		{
			throw std::runtime_error("Capture row pitch is smaller than its pixel width");
		}
		auto result = std::make_shared<RECFrame>();
		const auto &config = m_impl->m_config;
		const int left = config.m_regionWidth ? config.m_regionX - m_impl->m_monitorBounds.left : 0;
		const int top = config.m_regionWidth ? config.m_regionY - m_impl->m_monitorBounds.top : 0;
		result->m_width = config.m_regionWidth ? config.m_regionWidth : size.Width;
		result->m_height = config.m_regionWidth ? config.m_regionHeight : size.Height;
		if (left < 0 || top < 0 || left + result->m_width > size.Width || top + result->m_height > size.Height)
		{
			throw std::runtime_error("Capture region is outside the current surface");
		}
		result->m_sequence = ++m_impl->m_sequence;
		result->m_pixels.resize(static_cast<std::size_t>(result->m_width) * result->m_height * 4);
		for (int y = 0; y < result->m_height; ++y)
		{
			std::memcpy(result->m_pixels.data() + static_cast<std::size_t>(y) * result->m_width * 4,
				static_cast<const std::uint8_t *>(mapped.pData) + static_cast<std::size_t>(y + top) * mapped.RowPitch + left * 4,
				static_cast<std::size_t>(result->m_width) * 4);
		}
		m_impl->m_context->Unmap(m_impl->m_staging.get(), 0);
		mappedActive = false;
		frame.Close();
		return result;
	}
	catch (...)
	{
		if (mappedActive) { m_impl->m_context->Unmap(m_impl->m_staging.get(), 0); }
		throw;
	}
}
std::string RECScreenCapture::endReason() const { return m_impl->m_endReason; }
}
