// compositor.h: Shared normalized ink and bounded runtime layers. Created 2026-12-03.
#ifndef REC_COMPOSITOR_H
#define REC_COMPOSITOR_H
#include <cstdint>
#include <QElapsedTimer>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include "core/types.h"
namespace rec
{
QImage InkLayer(const QSize &size, const QJsonArray &strokes);
void BlendOverlay(RECFrame &frame, const QImage &ink, const QJsonObject &state,
	const QImage &camera, std::uint64_t now);
class RECCompositor
{
public:
	explicit RECCompositor(const QString &statePath);
	bool isActive();
	void apply(RECFrame &frame);
private:
	QString m_path;
	QJsonObject m_state;
	QImage m_ink;
	QImage m_camera;
	QElapsedTimer m_poll;
	qint64 m_stamp = -1;
	qint64 m_size = -1;
	qint64 m_cameraStamp = -1;
	QString m_cameraPath;
	void refresh();
};
}
#endif
