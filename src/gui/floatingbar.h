// floatingbar.h: Draggable, capture-excluded recording transport. Created 2026-12-03.
#ifndef REC_FLOATING_BAR_H
#define REC_FLOATING_BAR_H
#include <functional>
#include <QWidget>
class QLabel;
class QPushButton;
class QMouseEvent;
class QShowEvent;
namespace rec
{
class RECFloatingBar : public QWidget
{
public:
	RECFloatingBar();
	void updateState(const QString &clock, bool paused, bool busy, bool drawing = false, bool canUndo = false);
	bool isExcluded() const;
	std::function<void(const QString &)> m_command;
	std::function<void()> m_snapshot;
	std::function<void()> m_annotate;
	std::function<void()> m_undo;
protected:
	virtual void showEvent(QShowEvent *event) override;
	virtual void mousePressEvent(QMouseEvent *event) override;
	virtual void mouseMoveEvent(QMouseEvent *event) override;
private:
	QLabel *m_clock = nullptr;
	QPushButton *m_pause = nullptr;
	QPushButton *m_stop = nullptr;
	QPushButton *m_shot = nullptr;
	QPushButton *m_draw = nullptr;
	QPushButton *m_undoButton = nullptr;
	QPoint m_dragOffset;
	bool m_paused = false;
	bool m_excluded = false;
};
}
#endif
