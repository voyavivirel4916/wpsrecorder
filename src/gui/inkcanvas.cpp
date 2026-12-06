// inkcanvas.cpp: Ink stays editable while encoded through the shared compositor. Created 2026-12-03.
#include "inkcanvas.h"
#include <QJsonObject>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <Windows.h>
#include "overlay/compositor.h"
namespace rec
{
RECInkCanvas::RECInkCanvas() : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
{
	setAttribute(Qt::WA_TranslucentBackground); setCursor(Qt::CrossCursor); setMouseTracking(true);
	setWindowTitle("Recorder Ink");
}
QJsonArray RECInkCanvas::document() const
{
	auto result = m_strokes;
	if (!m_points.isEmpty())
	{
		result.append(QJsonObject{{"tool", m_tool}, {"color", m_color.name()}, {"width", m_width}, {"points", m_points}});
	}
	return result;
}
void RECInkCanvas::setTool(const QString &tool, const QColor &color, int width)
{
	if (m_pressed) { m_strokes = document(); m_points = QJsonArray(); m_pressed = false; }
	m_tool = tool; m_color = color; m_width = width;
}
bool RECInkCanvas::present(const QRect &target, bool drawing, bool visible)
{
	const bool available = visible && !target.isEmpty();
	drawing = drawing && available;
	bool committed = false;
	if (!drawing && m_pressed)
	{
		m_strokes = document(); m_points = QJsonArray(); m_pressed = false; committed = true;
	}
	if (m_drawing != drawing)
	{
		m_drawing = drawing; m_excludedWindow = 0; setWindowFlag(Qt::WindowTransparentForInput, !drawing); update();
	}
	if (!available) { hide(); if (committed) { changed(); } return true; }
	if (geometry() != target) { setGeometry(target); update(); }
	updateInputMask();
	if (!isVisible()) { show(); }
	if (m_excludedWindow != winId())
	{
		if (!SetWindowDisplayAffinity(reinterpret_cast<HWND>(winId()), 0x11)) { hide(); return false; }
		m_excludedWindow = winId();
	}
	if (committed) { changed(); }
	return true;
}
void RECInkCanvas::setInputExclusions(const QList<QRect> &rectangles)
{
	if (m_inputExclusions == rectangles) { return; }
	m_inputExclusions = rectangles; updateInputMask();
}
void RECInkCanvas::updateInputMask()
{
	m_inputRegion = QRegion(rect());
	if (m_drawing)
	{
		for (const auto &global : m_inputExclusions) { m_inputRegion -= QRegion(global.translated(-geometry().topLeft())); }
	}
	if (!m_drawing || m_inputRegion == QRegion(rect())) { if (!mask().isEmpty()) { clearMask(); } return; }
	// An empty QWidget mask means no mask, so use an off-window region for a fully excluded target.
	const auto wanted = m_inputRegion.isEmpty() ? QRegion(QRect(-2, -2, 1, 1)) : m_inputRegion;
	if (mask() != wanted) { setMask(wanted); }
}
void RECInkCanvas::paintEvent(QPaintEvent *)
{
	QPainter painter(this);
	// A zero-alpha layered window is transparent to native Windows mouse hit testing.
	if (m_drawing) { painter.fillRect(rect(), QColor(0, 0, 0, 1)); }
	painter.drawImage(0, 0, InkLayer(size(), document()));
}
void RECInkCanvas::changed() { update(); if (m_changed) { m_changed(); } }
void RECInkCanvas::undo()
{
	m_pressed = false; m_points = QJsonArray();
	if (!m_strokes.isEmpty()) { m_strokes.removeLast(); }
	changed();
}
void RECInkCanvas::clear() { m_strokes = QJsonArray(); m_points = QJsonArray(); m_pressed = false; changed(); }
void RECInkCanvas::appendPoint(const QPoint &point)
{
	const QJsonArray normalized{qBound(0.0, static_cast<double>(point.x()) / width(), 1.0),
		qBound(0.0, static_cast<double>(point.y()) / height(), 1.0)};
	if ((m_tool == "rectangle" || m_tool == "arrow") && m_points.size() == 2) { m_points[1] = normalized; }
	else if (m_points.size() < 2048) { m_points.append(normalized); }
}
void RECInkCanvas::mousePressEvent(QMouseEvent *event)
{
	if (!m_drawing || !m_inputRegion.contains(event->pos()) || event->button() != Qt::LeftButton) { return; }
	int count = 0; for (const auto &entry : m_strokes) { count += entry.toObject().value("points").toArray().size(); }
	if (m_strokes.size() >= 255 || count >= 7900) { if (m_error) { m_error("Annotation limit reached; clear or undo ink"); } return; }
	m_pressed = true; m_points = QJsonArray(); appendPoint(event->pos()); changed();
}
void RECInkCanvas::mouseMoveEvent(QMouseEvent *event)
{
	const bool overControls = m_drawing && !m_inputRegion.contains(event->pos());
	setCursor(overControls ? Qt::ArrowCursor : Qt::CrossCursor);
	if (overControls)
	{
		if (m_pressed) { m_strokes = document(); m_points = QJsonArray(); m_pressed = false; releaseMouse(); changed(); }
		return;
	}
	if (!m_pressed) { return; }
	if (!(event->buttons() & Qt::LeftButton))
	{
		m_strokes = document(); m_points = QJsonArray(); m_pressed = false; changed(); return;
	}
	appendPoint(event->pos()); changed();
}
void RECInkCanvas::mouseReleaseEvent(QMouseEvent *event)
{
	if (!m_pressed || event->button() != Qt::LeftButton) { return; }
	appendPoint(event->pos()); m_strokes = document(); m_points = QJsonArray(); m_pressed = false; changed();
}
void RECInkCanvas::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Escape) { if (m_finishDrawing) { m_finishDrawing(); } event->accept(); }
	else { QWidget::keyPressEvent(event); }
}
}
