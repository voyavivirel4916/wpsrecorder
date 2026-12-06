// regionselector.h: Logical mouse selection mapped to physical monitor pixels. Created 2026-12-02.
#ifndef REC_REGION_SELECTOR_H
#define REC_REGION_SELECTOR_H
#include <QDialog>
#include <QRect>
class QScreen;
class QMouseEvent;
class QPaintEvent;
class QKeyEvent;
namespace rec
{
QRect MapPhysicalRegion(const QRect &selection, const QSize &logicalSize, const QRect &physicalScreen);
QRect PhysicalScreenBounds(QScreen *screen);
class RECRegionSelector : public QDialog
{
public:
	RECRegionSelector(QScreen *screen, const QString &hint);
	QRect physicalRegion() const;
	bool isAvailable() const { return !m_physicalScreen.isEmpty(); }
protected:
	virtual void paintEvent(QPaintEvent *event) override;
	virtual void mousePressEvent(QMouseEvent *event) override;
	virtual void mouseMoveEvent(QMouseEvent *event) override;
	virtual void mouseReleaseEvent(QMouseEvent *event) override;
	virtual void keyPressEvent(QKeyEvent *event) override;
private:
	QRect m_physicalScreen;
	QRect m_selected;
	QPoint m_anchor;
	QString m_hint;
	bool m_dragging = false;
};
}
#endif
