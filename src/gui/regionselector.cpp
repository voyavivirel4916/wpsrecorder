// regionselector.cpp: Single-monitor translucent drag overlay. Created 2026-12-02.
#include "regionselector.h"
#include <cmath>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QWindow>
#include <Windows.h>

namespace rec
{
namespace
{
struct RECMonitorQuery { QString m_name; QRect m_bounds; };
BOOL CALLBACK FindMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM context)
{
	auto *query = reinterpret_cast<RECMonitorQuery *>(context);
	MONITORINFOEXW info{};
	info.cbSize = sizeof(info);
	if (GetMonitorInfoW(monitor, &info) && QString::fromWCharArray(info.szDevice) == query->m_name)
	{
		query->m_bounds = QRect(info.rcMonitor.left, info.rcMonitor.top, info.rcMonitor.right - info.rcMonitor.left, info.rcMonitor.bottom - info.rcMonitor.top);
		return FALSE;
	}
	return TRUE;
}
}

QRect PhysicalScreenBounds(QScreen *screen)
{
	if (!screen) { return QRect(); }
	RECMonitorQuery query{screen->name(), QRect()};
	EnumDisplayMonitors(nullptr, nullptr, FindMonitor, reinterpret_cast<LPARAM>(&query));
	return query.m_bounds;
}

RECRegionSelector::RECRegionSelector(QScreen *screen, const QString &hint) : m_hint(hint)
{
	setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
	setAttribute(Qt::WA_TranslucentBackground);
	setCursor(Qt::CrossCursor);
	setMouseTracking(true);
	m_physicalScreen = PhysicalScreenBounds(screen);
	winId();
	windowHandle()->setScreen(screen);
	setGeometry(screen->geometry());
}

QRect RECRegionSelector::physicalRegion() const
{
	return MapPhysicalRegion(m_selected, size(), m_physicalScreen);
}

QRect MapPhysicalRegion(const QRect &selection, const QSize &logicalSize, const QRect &physicalScreen)
{
	if (physicalScreen.isEmpty() || selection.isEmpty() || logicalSize.isEmpty()) { return QRect(); }
	const auto bounded = selection.intersected(QRect(QPoint(0, 0), logicalSize));
	if (bounded.isEmpty()) { return QRect(); }
	const double scaleX = static_cast<double>(physicalScreen.width()) / logicalSize.width();
	const double scaleY = static_cast<double>(physicalScreen.height()) / logicalSize.height();
	const int left = static_cast<int>(std::floor(bounded.x() * scaleX));
	const int top = static_cast<int>(std::floor(bounded.y() * scaleY));
	const int right = static_cast<int>(std::ceil((bounded.x() + bounded.width()) * scaleX));
	const int bottom = static_cast<int>(std::ceil((bounded.y() + bounded.height()) * scaleY));
	return QRect(physicalScreen.x() + left, physicalScreen.y() + top, right - left, bottom - top).intersected(physicalScreen);
}

void RECRegionSelector::paintEvent(QPaintEvent *)
{
	QPainter painter(this);
	painter.fillRect(rect(), QColor(0, 0, 0, 120));
	if (!m_selected.isEmpty())
	{
		painter.setCompositionMode(QPainter::CompositionMode_Clear);
		painter.fillRect(m_selected, Qt::transparent);
		painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
		painter.setPen(QPen(QColor(50, 213, 160), 2));
		painter.drawRect(m_selected);
		const auto region = physicalRegion();
		painter.drawText(m_selected.topLeft() + QPoint(8, 22), QString("%1 x %2 px").arg(region.width()).arg(region.height()));
	}
	painter.fillRect(QRect(20, 20, width() - 40, 48), QColor(17, 27, 38, 230));
	painter.setPen(Qt::white);
	painter.drawText(QRect(32, 20, width() - 64, 48), Qt::AlignVCenter, m_hint);
}
void RECRegionSelector::mousePressEvent(QMouseEvent *event)
{
	if (event->button() != Qt::LeftButton) { return; }
	m_anchor = event->pos();
	m_dragging = true;
	m_selected = QRect();
	update();
}
void RECRegionSelector::mouseMoveEvent(QMouseEvent *event)
{
	if (!m_dragging) { return; }
	m_selected = QRect(m_anchor, event->pos()).normalized().intersected(rect());
	update();
}
void RECRegionSelector::mouseReleaseEvent(QMouseEvent *event)
{
	if (event->button() != Qt::LeftButton || !m_dragging) { return; }
	m_dragging = false;
	m_selected = QRect(m_anchor, event->pos()).normalized().intersected(rect());
	if (physicalRegion().width() >= 2 && physicalRegion().height() >= 2) { accept(); }
}
void RECRegionSelector::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Escape) { reject(); }
	else { QDialog::keyPressEvent(event); }
}
}
