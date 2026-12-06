// capturetools.cpp: Visible window discovery and atomic PNG output. Created 2026-12-02.
#include "capturetools.h"
#include <chrono>
#include <stdexcept>
#include <thread>
#include <QFile>
#include <QImage>
#include <QImageWriter>
#include <QJsonArray>
#include <Windows.h>
#include <dwmapi.h>
#include "capture/screencapture.h"
#include "overlay/compositor.h"

namespace rec
{
namespace
{
BOOL CALLBACK CollectWindow(HWND window, LPARAM context)
{
	if (!IsWindowVisible(window) || IsIconic(window) || GetWindowTextLengthW(window) == 0) { return TRUE; }
	DWORD cloaked = 0;
	DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
	if (cloaked) { return TRUE; }
	wchar_t title[1024]{};
	GetWindowTextW(window, title, 1024);
	RECT rect{};
	if (!GetWindowRect(window, &rect) || rect.right <= rect.left || rect.bottom <= rect.top) { return TRUE; }
	// Win32 enumeration passes the caller-owned JSON array through an integer context slot.
	auto *result = reinterpret_cast<QJsonArray *>(context);
	result->append(QJsonObject{{"handle", QString::number(reinterpret_cast<std::uintptr_t>(window))},
		{"title", QString::fromWCharArray(title)}, {"x", static_cast<int>(rect.left)}, {"y", static_cast<int>(rect.top)},
		{"width", static_cast<int>(rect.right - rect.left)}, {"height", static_cast<int>(rect.bottom - rect.top)}});
	return TRUE;
}
}

QJsonObject ListWindows()
{
	QJsonArray windows;
	EnumWindows(CollectWindow, reinterpret_cast<LPARAM>(&windows));
	return {{"ok", true}, {"windows", windows}};
}

QJsonObject Screenshot(const RECConfig &config)
{
	RECScreenCapture capture;
	capture.open(config);
	std::shared_ptr<RECFrame> frame;
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
	while (!frame && std::chrono::steady_clock::now() < deadline)
	{
		frame = capture.next();
		if (!capture.endReason().empty()) { throw std::runtime_error("Screenshot target ended"); }
		if (!frame) { std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
	}
	if (!frame) { throw std::runtime_error("Screenshot target did not produce a frame"); }
	RECCompositor compositor(QString::fromStdWString(config.m_overlayState.wstring()));
	if (compositor.isActive()) { compositor.apply(*frame); }
	const auto output = QString::fromStdWString(config.m_output.wstring());
	const auto temporary = output + ".part";
	if (QFile::exists(output)) { throw std::runtime_error("Screenshot output already exists"); }
	QFile file(temporary);
	if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) { throw std::runtime_error("Cannot create screenshot temporary file"); }
	const QImage image(frame->m_pixels.data(), frame->m_width, frame->m_height, frame->m_width * 4, QImage::Format_RGB32);
	QImageWriter writer(&file, "png");
	if (!writer.write(image)) { throw std::runtime_error("Cannot encode PNG screenshot"); }
	if (!file.flush() || file.error() != QFileDevice::NoError) { throw std::runtime_error("Cannot flush PNG screenshot"); }
	file.close();
	if (file.error() != QFileDevice::NoError) { throw std::runtime_error("Cannot close PNG screenshot"); }
	if (!QFile::rename(temporary, output)) { throw std::runtime_error("Cannot finalize PNG screenshot"); }
	return {{"ok", true}, {"output", output}, {"width", frame->m_width}, {"height", frame->m_height}};
}
}
