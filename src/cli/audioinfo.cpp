// audioinfo.cpp: Read-only default endpoint diagnostics. Created 2026-12-02.
#include "audioinfo.h"
#include <Windows.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <functiondiscoverykeys_devpkey.h>
#include <winrt/base.h>

namespace rec
{
namespace
{
QJsonObject Endpoint(IMMDeviceEnumerator *enumerator, EDataFlow flow)
{
	try
	{
		winrt::com_ptr<IMMDevice> device;
		winrt::check_hresult(enumerator->GetDefaultAudioEndpoint(flow, eConsole, device.put()));
		winrt::com_ptr<IPropertyStore> properties;
		winrt::check_hresult(device->OpenPropertyStore(STGM_READ, properties.put()));
		PROPVARIANT name{};
		winrt::check_hresult(properties->GetValue(PKEY_Device_FriendlyName, &name));
		const auto text = name.vt == VT_LPWSTR ? QString::fromWCharArray(name.pwszVal) : QString("Unknown endpoint");
		PropVariantClear(&name);
		winrt::com_ptr<IAudioEndpointVolume> volume;
		winrt::check_hresult(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, volume.put_void()));
		BOOL muted = FALSE;
		float level = 0;
		DWORD state = 0;
		winrt::check_hresult(volume->GetMute(&muted));
		winrt::check_hresult(volume->GetMasterVolumeLevelScalar(&level));
		winrt::check_hresult(device->GetState(&state));
		return {{"name", text}, {"muted", muted != FALSE}, {"volume", level}, {"state", static_cast<int>(state)}};
	}
	catch (const winrt::hresult_error &error) { return {{"error", QString::fromStdWString(error.message().c_str())}}; }
}
}
QJsonObject AudioDiagnostics()
{
	winrt::init_apartment(winrt::apartment_type::multi_threaded);
	struct RECApartment { ~RECApartment() { winrt::uninit_apartment(); } } apartment;
	auto enumerator = winrt::create_instance<IMMDeviceEnumerator>(__uuidof(MMDeviceEnumerator));
	return {{"ok", true}, {"mic", Endpoint(enumerator.get(), eCapture)}, {"system", Endpoint(enumerator.get(), eRender)}};
}
}
