// inkcanvas.h: Transparent normalized drawing surface. Created 2026-12-03.
#ifndef REC_INK_CANVAS_H
#define REC_INK_CANVAS_H
#include <functional>
#include <QColor>
#include <QImage>
#include <QList>
#include <QRect>
#include <QRegion>
#include <QJsonArray>
#include <QWidget>
class QMouseEvent;
class QKeyEvent;
namespace rec
{
class RECInkCanvas : public QWidget
{
public:
	RECInkCanvas();
	QJsonArray document() const;
	void setTool(const QString &tool, const QColor &color, int width);
	bool present(const QRect &target, bool drawing, bool visible);
	void setInputExclusions(const QList<QRect> &rectangles);
	void undo();
	void clear();
	std::function<void()> m_changed;
	std::function<void()> m_finishDrawing;
	std::function<void(const QString &)> m_error;
protected:
	virtual void paintEvent(QPaintEvent *event) override;
	virtual void mousePressEvent(QMouseEvent *event) override;
	virtual void mouseMoveEvent(QMouseEvent *event) override;
	virtual void mouseReleaseEvent(QMouseEvent *event) override;
	virtual void keyPressEvent(QKeyEvent *event) override;
private:
	QJsonArray m_strokes;
	QJsonArray m_points;
	QString m_tool = "pen";
	QColor m_color{Qt::yellow};
	int m_width = 8;
	WId m_excludedWindow = 0;
	bool m_drawing = false;
	bool m_pressed = false;
	QList<QRect> m_inputExclusions;
	QRegion m_inputRegion;
	void updateInputMask();
	void appendPoint(const QPoint &point);
	void changed();
};
}
#endif
