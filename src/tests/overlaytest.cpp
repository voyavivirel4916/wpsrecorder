// overlaytest.cpp: Deterministic encoded-layer pixels and validation bounds. Created 2026-12-03.
#include <iostream>
#include <stdexcept>
#include <QCoreApplication>
#include <QJsonArray>
#include "overlay/compositor.h"
namespace
{
void Require(bool value, const char *message) { if (!value) { throw std::runtime_error(message); } }
rec::RECFrame RedFrame()
{
	rec::RECFrame result; result.m_width = 320; result.m_height = 180; result.m_pixels.resize(320 * 180 * 4);
	for (std::size_t index = 0; index < result.m_pixels.size(); index += 4) { result.m_pixels[index + 2] = 240; result.m_pixels[index + 3] = 255; }
	return result;
}
int Green(const rec::RECFrame &frame, int x, int y) { return frame.m_pixels[(y * frame.m_width + x) * 4 + 1]; }
}
int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	try
	{
		const QJsonObject pen{{"tool", "pen"}, {"color", "#0000ff"}, {"width", 60},
			{"points", QJsonArray{QJsonArray{.2, .5}, QJsonArray{.8, .5}}}};
		const auto ink = rec::InkLayer(QSize(320, 180), QJsonArray{pen});
		Require(qBlue(ink.pixel(160, 90)) > 200 && qAlpha(ink.pixel(160, 90)) > 200, "Pen pixels missing");
		auto eraser = pen; eraser["tool"] = "eraser";
		const auto erased = rec::InkLayer(QSize(320, 180), QJsonArray{pen, eraser});
		Require(qAlpha(erased.pixel(160, 90)) == 0, "Eraser did not clear only ink");
		auto frame = RedFrame(); rec::BlendOverlay(frame, erased, {}, {}, 1100);
		Require(frame.m_pixels[(90 * 320 + 160) * 4 + 2] == 240, "Erasing damaged source video");
		QImage camera(40, 30, QImage::Format_RGB32); camera.fill(Qt::green);
		const QJsonObject state{{"camera", QJsonObject{{"enabled", true}, {"rect", QJsonArray{.6, .6, .3, .3}}}},
			{"click", QJsonObject{{"enabled", true}, {"point", QJsonArray{.3, .3}}, {"time_ms", 1000}, {"color", "#00ff00"}, {"radius", 100}}}};
		rec::BlendOverlay(frame, {}, state, camera, 1100);
		Require(Green(frame, 256, 144) > 200, "Camera was not composited into target rectangle");
		Require(Green(frame, 96, 54) > 30, "Click feedback missing");
		frame = RedFrame(); rec::BlendOverlay(frame, {}, state, {}, 2000);
		Require(Green(frame, 96, 54) == 0, "Expired click persisted");
		auto tiny = state; tiny["camera"] = QJsonObject{{"enabled", true}, {"rect", QJsonArray{.5, .5, .0125, .0125}}};
		rec::BlendOverlay(frame, {}, tiny, camera, 2000);
		bool rejected = false; auto invalid = pen; invalid["tool"] = "unknown";
		try { rec::InkLayer(QSize(320, 180), QJsonArray{invalid}); } catch (const std::exception &) { rejected = true; }
		Require(rejected, "Unknown annotation tool accepted");
		for (const auto &tool : {"highlighter", "rectangle", "arrow"})
		{
			auto shape = pen; shape["tool"] = tool;
			Require(!rec::InkLayer(QSize(320, 180), QJsonArray{shape}).isNull(), "Shape tool failed");
		}
		std::cout << "PASS: pen, highlighter, eraser, rectangle, arrow, camera pixels, click expiry, invalid tool\n"; return 0;
	}
	catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
}
