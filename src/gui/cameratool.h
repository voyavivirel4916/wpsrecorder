// cameratool.h: Owned camera decoder, bounded frames and movable preview. Created 2026-12-03.
#ifndef REC_CAMERA_TOOL_H
#define REC_CAMERA_TOOL_H
#include <functional>
#include <memory>
#include <QElapsedTimer>
#include <QImage>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QRectF>
#include <QTimer>
namespace rec
{
class RECCameraPreview;
class RECCameraTool : public QObject
{
public:
	explicit RECCameraTool(const QString &imagePath);
	virtual ~RECCameraTool() override;
	bool startDevice(const QString &device);
	bool startFile(const QString &path);
	void stop();
	void setTarget(const QRect &target);
	void setScale(int percent);
	bool isRunning() const;
	QJsonObject state() const;
	std::function<void()> m_changed;
	std::function<void(const QString &)> m_error;
private:
	QProcess m_process;
	QTimer m_watchdog;
	QElapsedTimer m_frameClock;
	std::unique_ptr<RECCameraPreview> m_preview;
	QString m_path;
	QByteArray m_buffer;
	QByteArray m_log;
	QRect m_target;
	QRectF m_rect{.7, .65, .25, .25};
	bool m_hasFrame = false;
	bool m_stopping = false;
	bool start(const QStringList &input);
	void readFrames();
	void fitToTarget();
};
}
#endif
