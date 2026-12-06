// compositor.cpp: Blend effects on a private BGRA copy, never the mailbox frame. Created 2026-12-03.
#include "compositor.h"
#include <cmath>
#include <stdexcept>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonDocument>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <Windows.h>
namespace rec
{
namespace
{
double Bounded(const QJsonValue &value, double minimum, double maximum)
{
	if (!value.isDouble() || !std::isfinite(value.toDouble()) || value.toDouble() < minimum || value.toDouble() > maximum)
	{
		throw std::runtime_error("Overlay numeric value is outside supported bounds");
	}
	return value.toDouble();
}
QPointF Point(const QJsonValue &value, const QSize &size)
{
	const auto point = value.toArray();
	if (point.size() != 2) { throw std::runtime_error("Overlay point requires two coordinates"); }
	return QPointF(Bounded(point[0], 0, 1) * size.width(), Bounded(point[1], 0, 1) * size.height());
}
QColor Color(const QJsonValue &value)
{
	const QColor result(value.toString());
	if (!result.isValid()) { throw std::runtime_error("Invalid overlay color"); }
	return result;
}
bool ClickVisible(const QJsonObject &click, std::uint64_t now)
{
	const double timestamp = click.value("time_ms").toDouble();
	return click.value("enabled").toBool() && timestamp > 0 && timestamp <= static_cast<double>(now)
		&& static_cast<double>(now) - timestamp < 600;
}
}

QImage InkLayer(const QSize &size, const QJsonArray &strokes)
{
	if (size.width() <= 0 || size.height() <= 0 || size.width() > 8192 || size.height() > 8192 || strokes.size() > 256)
	{
		throw std::runtime_error("Overlay layer exceeds its bounds");
	}
	QImage result(size, QImage::Format_ARGB32_Premultiplied);
	if (result.isNull()) { throw std::bad_alloc(); }
	result.fill(Qt::transparent);
	QPainter painter(&result); painter.setRenderHint(QPainter::Antialiasing);
	int totalPoints = 0;
	for (const auto &entry : strokes)
	{
		const auto stroke = entry.toObject();
		const auto tool = stroke.value("tool").toString();
		if (!QStringList{"pen", "highlighter", "eraser", "rectangle", "arrow"}.contains(tool))
		{
			throw std::runtime_error("Unknown annotation tool");
		}
		const auto points = stroke.value("points").toArray();
		totalPoints += points.size();
		if (points.isEmpty() || points.size() > 2048 || totalPoints > 10000) { throw std::runtime_error("Annotation point limit reached"); }
		auto color = Color(stroke.value("color"));
		if (tool == "highlighter") { color.setAlpha(80); }
		const double width = Bounded(stroke.value("width"), 1, 160) * size.height() / 1080;
		painter.setCompositionMode(tool == "eraser" ? QPainter::CompositionMode_Clear : QPainter::CompositionMode_SourceOver);
		painter.setPen(QPen(color, qMax(1.0, width), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)); painter.setBrush(Qt::NoBrush);
		const auto first = Point(points.first(), size); const auto last = Point(points.last(), size);
		if (tool == "rectangle") { painter.drawRect(QRectF(first, last).normalized()); }
		else if (tool == "arrow")
		{
			painter.drawLine(first, last);
			const double angle = std::atan2(last.y() - first.y(), last.x() - first.x());
			const double head = qMax(8.0, width * 3);
			painter.drawLine(last, last - QPointF(head * std::cos(angle - .5), head * std::sin(angle - .5)));
			painter.drawLine(last, last - QPointF(head * std::cos(angle + .5), head * std::sin(angle + .5)));
		}
		else
		{
			QPainterPath path(first);
			for (int index = 1; index < points.size(); ++index) { path.lineTo(Point(points[index], size)); }
			if (points.size() == 1) { painter.drawPoint(first); } else { painter.drawPath(path); }
		}
	}
	return result;
}

void BlendOverlay(RECFrame &frame, const QImage &ink, const QJsonObject &state,
	const QImage &camera, std::uint64_t now)
{
	if (frame.m_width <= 0 || frame.m_height <= 0 || frame.m_pixels.size() < static_cast<std::size_t>(frame.m_width) * frame.m_height * 4)
	{
		throw std::runtime_error("Invalid compositor frame");
	}
	QImage target(frame.m_pixels.data(), frame.m_width, frame.m_height, frame.m_width * 4, QImage::Format_RGB32);
	QPainter painter(&target); painter.setRenderHint(QPainter::Antialiasing); painter.setRenderHint(QPainter::SmoothPixmapTransform);
	if (!ink.isNull()) { painter.drawImage(QRect(0, 0, frame.m_width, frame.m_height), ink); }
	const auto cameraState = state.value("camera").toObject();
	if (cameraState.value("enabled").toBool() && !camera.isNull())
	{
		const auto rect = cameraState.value("rect").toArray();
		if (rect.size() != 4) { throw std::runtime_error("Camera rectangle requires four values"); }
		const double x = Bounded(rect[0], 0, 1); const double y = Bounded(rect[1], 0, 1);
		const double width = Bounded(rect[2], 0, 1); const double height = Bounded(rect[3], 0, 1);
		if (width <= 0 || height <= 0 || x + width > 1.0001 || y + height > 1.0001) { throw std::runtime_error("Camera rectangle exceeds target"); }
		painter.drawImage(QRectF(x * frame.m_width, y * frame.m_height, width * frame.m_width, height * frame.m_height), camera);
	}
	const auto click = state.value("click").toObject();
	if (ClickVisible(click, now))
	{
		const auto center = Point(click.value("point"), target.size());
		auto color = Color(click.value("color")); color.setAlpha(100);
		const double radius = Bounded(click.value("radius"), 8, 200) * frame.m_height / 1080;
		painter.setBrush(color); painter.setPen(QPen(color, 2)); painter.drawEllipse(center, radius, radius);
	}
}

RECCompositor::RECCompositor(const QString &statePath) : m_path(statePath) { m_poll.start(); }

void RECCompositor::refresh()
{
	if (m_path.isEmpty()) { return; }
	if (m_stamp >= 0 && m_poll.elapsed() < 50) { return; }
	m_poll.restart();
	const QFileInfo info(m_path);
	if (!info.isFile() || info.size() > 1024 * 1024) { throw std::runtime_error("Overlay state is missing or too large"); }
	const auto stamp = info.lastModified().toMSecsSinceEpoch();
	if (stamp != m_stamp || info.size() != m_size)
	{
		QFile file(m_path);
		if (!file.open(QIODevice::ReadOnly)) { throw std::runtime_error("Cannot read overlay state"); }
		const auto document = QJsonDocument::fromJson(file.readAll());
		if (!document.isObject()) { throw std::runtime_error("Overlay state must be a JSON object"); }
		m_state = document.object(); m_stamp = stamp; m_size = info.size(); m_ink = QImage();
	}
	const auto camera = m_state.value("camera").toObject();
	const auto path = camera.value("path").toString();
	const QFileInfo cameraInfo(path);
	const auto cameraStamp = cameraInfo.lastModified().toMSecsSinceEpoch();
	if (camera.value("enabled").toBool() && (path != m_cameraPath || cameraStamp != m_cameraStamp))
	{
		QImageReader reader(path);
		const auto size = reader.size();
		if (!cameraInfo.isFile() || cameraInfo.size() > 8 * 1024 * 1024 || size.width() <= 0 || size.height() <= 0 || size.width() > 1280 || size.height() > 720)
		{
			throw std::runtime_error("Camera snapshot is unavailable or exceeds bounds");
		}
		m_camera = reader.read();
		if (m_camera.isNull()) { throw std::runtime_error("Cannot decode camera snapshot"); }
		m_cameraPath = path; m_cameraStamp = cameraStamp;
	}
}

bool RECCompositor::isActive()
{
	refresh();
	return !m_state.value("strokes").toArray().isEmpty()
		|| (m_state.value("camera").toObject().value("enabled").toBool() && !m_camera.isNull())
		|| ClickVisible(m_state.value("click").toObject(), GetTickCount64());
}

void RECCompositor::apply(RECFrame &frame)
{
	refresh();
	if (m_ink.size() != QSize(frame.m_width, frame.m_height)) { m_ink = InkLayer(QSize(frame.m_width, frame.m_height), m_state.value("strokes").toArray()); }
	BlendOverlay(frame, m_ink, m_state, m_camera, GetTickCount64());
}
}
