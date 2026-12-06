// cameratool.cpp: Raw camera frames become an atomic snapshot for the recorder worker. Created 2026-12-03.
#include "cameratool.h"
#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QMouseEvent>
#include <QPainter>
#include <QSaveFile>
#include <QWidget>
#include <Windows.h>
namespace rec
{
class RECCameraPreview : public QWidget
{
public:
	RECCameraPreview() : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
	{
		setWindowTitle("Recorder Camera"); setMouseTracking(true);
	}
	QImage m_image;
	QRect m_target;
	std::function<void(const QRectF &)> m_moved;
	bool present(const QRect &target, const QRectF &normalized)
	{
		m_target = target;
		if (target.isEmpty()) { hide(); return true; }
		if (!m_dragging)
		{
			setGeometry(target.x() + static_cast<int>(normalized.x() * target.width()), target.y() + static_cast<int>(normalized.y() * target.height()),
				qMax(1, static_cast<int>(normalized.width() * target.width())), qMax(1, static_cast<int>(normalized.height() * target.height())));
		}
		if (!isVisible()) { show(); }
		if (!SetWindowDisplayAffinity(reinterpret_cast<HWND>(winId()), 0x11)) { hide(); return false; }
		return true;
	}
protected:
	virtual void paintEvent(QPaintEvent *) override
	{
		QPainter painter(this); painter.drawImage(rect(), m_image); painter.setPen(QPen(Qt::white, 2)); painter.drawRect(rect().adjusted(1, 1, -2, -2));
		painter.drawLine(width() - 12, height() - 2, width() - 2, height() - 12);
	}
	virtual void mousePressEvent(QMouseEvent *event) override
	{
		if (event->button() != Qt::LeftButton) { return; }
		m_dragging = true; m_resizing = event->pos().x() > width() - 18 && event->pos().y() > height() - 18;
		m_start = event->globalPos(); m_initial = geometry(); event->accept();
	}
	virtual void mouseMoveEvent(QMouseEvent *event) override
	{
		if (!m_dragging || m_target.isEmpty()) { return; }
		const auto delta = event->globalPos() - m_start;
		auto next = m_initial;
		if (m_resizing)
		{
			const int maximum = qMin(m_target.width(), m_target.height() * 16 / 9);
			const int width = qBound(qMin(48, maximum), m_initial.width() + delta.x(), maximum);
			next.setSize(QSize(width, qMax(1, width * 9 / 16)));
		}
		else { next.translate(delta); }
		next.moveLeft(qBound(m_target.left(), next.left(), m_target.right() - next.width() + 1));
		next.moveTop(qBound(m_target.top(), next.top(), m_target.bottom() - next.height() + 1));
		setGeometry(next);
		if (m_moved)
		{
			m_moved(QRectF(static_cast<double>(next.x() - m_target.x()) / m_target.width(), static_cast<double>(next.y() - m_target.y()) / m_target.height(),
				static_cast<double>(next.width()) / m_target.width(), static_cast<double>(next.height()) / m_target.height()));
		}
	}
	virtual void mouseReleaseEvent(QMouseEvent *event) override { if (event->button() == Qt::LeftButton) { m_dragging = false; } }
private:
	bool m_dragging = false;
	bool m_resizing = false;
	QPoint m_start;
	QRect m_initial;
};

RECCameraTool::RECCameraTool(const QString &imagePath) : m_preview(std::make_unique<RECCameraPreview>()), m_path(imagePath)
{
	m_preview->m_moved = [this](const QRectF &rect) { m_rect = rect; if (m_changed) { m_changed(); } };
	connect(&m_process, &QProcess::readyReadStandardOutput, this, [this] { readFrames(); });
	connect(&m_process, &QProcess::readyReadStandardError, this, [this] { m_log += m_process.readAllStandardError(); m_log = m_log.right(4000); });
	connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error)
	{
		if (error == QProcess::FailedToStart) { m_watchdog.stop(); m_hasFrame = false; m_preview->hide(); if (m_changed) { m_changed(); } if (m_error) { m_error(m_process.errorString()); } }
	});
	connect(&m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, [this](int, QProcess::ExitStatus)
	{
		m_hasFrame = false; m_preview->hide(); m_watchdog.stop();
		if (m_changed) { m_changed(); }
		if (!m_stopping && m_error) { m_error(QString::fromUtf8(m_log)); }
	});
	m_watchdog.setInterval(1000);
	connect(&m_watchdog, &QTimer::timeout, this, [this]
	{
		if (m_frameClock.elapsed() > (m_hasFrame ? 4000 : 12000))
		{
			stop(); if (m_error) { m_error("Camera stopped producing frames"); }
		}
	});
}
RECCameraTool::~RECCameraTool()
{
	m_stopping = true; m_watchdog.stop();
	if (m_process.state() != QProcess::NotRunning) { m_process.kill(); m_process.waitForFinished(3000); }
}
bool RECCameraTool::isRunning() const { return m_process.state() != QProcess::NotRunning; }
bool RECCameraTool::startDevice(const QString &device)
{
	if (device.isEmpty()) { return false; }
	return start({"-f", "dshow", "-rtbufsize", "64M", "-i", "video=" + device});
}
bool RECCameraTool::startFile(const QString &path)
{
	if (!QFileInfo(path).isFile()) { return false; }
	return start({"-stream_loop", "-1", "-re", "-i", path});
}
bool RECCameraTool::start(const QStringList &input)
{
	if (isRunning()) { return false; }
	m_hasFrame = false; m_stopping = false; m_buffer.clear(); m_log.clear(); m_frameClock.start();
	QStringList arguments{"-hide_banner", "-nostdin", "-v", "error"}; arguments << input;
	arguments << "-an" << "-vf" << "fps=10,scale=320:180:force_original_aspect_ratio=decrease,pad=320:180:(ow-iw)/2:(oh-ih)/2"
		<< "-pix_fmt" << "bgra" << "-f" << "rawvideo" << "pipe:1";
	m_process.start(QCoreApplication::applicationDirPath() + "/ffmpeg.exe", arguments); m_watchdog.start();
	if (m_changed) { m_changed(); } return true;
}
void RECCameraTool::stop()
{
	m_stopping = true; m_hasFrame = false; m_preview->hide(); m_watchdog.stop();
	if (isRunning()) { m_process.kill(); }
	if (m_changed) { m_changed(); }
}
void RECCameraTool::setTarget(const QRect &target)
{
	const bool changed = m_target.size() != target.size();
	m_target = target;
	if (changed) { fitToTarget(); if (m_changed) { m_changed(); } }
	if (m_hasFrame && !m_preview->present(m_target, m_rect)) { stop(); if (m_error) { m_error("Cannot exclude camera preview from capture"); } }
}
void RECCameraTool::setScale(int percent)
{
	const double width = qBound(.1, percent / 100.0, .5);
	m_rect.setWidth(width); fitToTarget();
	setTarget(m_target); if (m_changed) { m_changed(); }
}
void RECCameraTool::fitToTarget()
{
	if (m_target.isEmpty()) { return; }
	const double maximum = qMin(static_cast<double>(m_target.width()), m_target.height() * 16.0 / 9);
	const double pixels = qBound(qMin(1.0, maximum), m_rect.width() * m_target.width(), maximum);
	const double width = pixels / m_target.width(); const double height = pixels * 9 / 16 / m_target.height();
	m_rect.setSize(QSizeF(width, height)); m_rect.moveLeft(qBound(0.0, m_rect.x(), 1 - width)); m_rect.moveTop(qBound(0.0, m_rect.y(), 1 - height));
}
QJsonObject RECCameraTool::state() const
{
	return {{"enabled", m_hasFrame}, {"path", m_path}, {"rect", QJsonArray{m_rect.x(), m_rect.y(), m_rect.width(), m_rect.height()}}};
}
void RECCameraTool::readFrames()
{
	constexpr int FRAME_BYTES = 320 * 180 * 4;
	m_buffer += m_process.readAllStandardOutput();
	const int count = m_buffer.size() / FRAME_BYTES;
	if (!count) { return; }
	const QImage borrowed(reinterpret_cast<const uchar *>(m_buffer.constData() + (count - 1) * FRAME_BYTES), 320, 180, QImage::Format_RGB32);
	m_preview->m_image = borrowed.copy(); m_buffer.remove(0, count * FRAME_BYTES);
	QSaveFile file(m_path);
	if (!file.open(QIODevice::WriteOnly) || !m_preview->m_image.save(&file, "PNG") || !file.commit())
	{
		stop(); if (m_error) { m_error("Cannot save camera frame"); } return;
	}
	const bool first = !m_hasFrame; m_hasFrame = true; m_frameClock.restart(); m_preview->update(); setTarget(m_target);
	if (first && m_changed) { m_changed(); }
}
}
