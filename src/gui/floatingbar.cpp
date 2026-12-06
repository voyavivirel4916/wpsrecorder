// floatingbar.cpp: Reuses the main window's acknowledged async commands. Created 2026-12-03.
#include "floatingbar.h"
#include "uiwords.h"
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QShowEvent>
#include <Windows.h>
namespace rec
{
RECFloatingBar::RECFloatingBar() : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
{
	setObjectName("floatingBar"); setWindowTitle(UiText("floatingControls"));
	setStyleSheet("QWidget{background:#182b39;color:#eff9ff;} QPushButton{background:#2c4d60;border:1px solid #557c91;border-radius:6px;padding:8px 12px;} QPushButton:disabled{color:#718392;}");
	auto *layout = new QHBoxLayout(this); layout->setContentsMargins(12, 8, 12, 8);
	auto *grip = new QLabel("\xE2\x8B\xAE\xE2\x8B\xAE"); layout->addWidget(grip);
	m_clock = new QLabel("00:00:00"); m_clock->setMinimumWidth(84); m_clock->setObjectName("floatingClock"); layout->addWidget(m_clock);
	m_pause = new QPushButton(UiText("pause")); m_pause->setObjectName("floatingPause");
	m_shot = new QPushButton(UiText("screenshotShort")); m_shot->setObjectName("floatingScreenshot");
	m_stop = new QPushButton(UiText("stopShort")); m_stop->setObjectName("floatingStop");
	m_draw = new QPushButton(UiText("startDrawing")); m_draw->setObjectName("floatingDraw");
	connect(m_draw, &QPushButton::clicked, this, [this] { if (m_annotate) { m_annotate(); } });
	m_undoButton = new QPushButton(QString::fromUtf8("↶")); m_undoButton->setObjectName("floatingUndo");
	m_undoButton->setToolTip(UiText("undoInk")); m_undoButton->setAccessibleName(UiText("undoInk"));
	m_undoButton->setFixedWidth(42); m_undoButton->setStyleSheet("font-size:22px;padding:1px 4px;"); m_undoButton->setEnabled(false);
	connect(m_undoButton, &QPushButton::clicked, this, [this] { if (m_undo) { m_undo(); } });
	for (auto *button : {m_pause, m_draw, m_undoButton, m_shot, m_stop}) { layout->addWidget(button); }
	connect(m_pause, &QPushButton::clicked, this, [this] { if (m_command) { m_command(m_paused ? "--resume" : "--pause"); } });
	connect(m_stop, &QPushButton::clicked, this, [this] { if (m_command) { m_command("--stop"); } });
	connect(m_shot, &QPushButton::clicked, this, [this] { if (m_snapshot) { m_snapshot(); } });
	setCursor(Qt::ArrowCursor);
	move(160, 32);
}
void RECFloatingBar::updateState(const QString &clock, bool paused, bool busy, bool drawing, bool canUndo)
{
	m_undoButton->setEnabled(!busy && canUndo);
	m_draw->setText(UiText(drawing ? "finishDrawing" : "startDrawing"));
	m_clock->setText(clock); m_paused = paused; m_pause->setText(UiText(paused ? "resume" : "pause"));
	for (auto *button : {m_pause, m_draw, m_shot, m_stop}) { button->setEnabled(!busy); }
}
bool RECFloatingBar::isExcluded() const { return m_excluded; }
void RECFloatingBar::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	m_excluded = SetWindowDisplayAffinity(reinterpret_cast<HWND>(winId()), 0x11) != FALSE;
	if (!m_excluded) { setToolTip(UiText("captureExclusionError")); }
}
void RECFloatingBar::mousePressEvent(QMouseEvent *event)
{
	if (event->button() == Qt::LeftButton) { m_dragOffset = event->globalPos() - frameGeometry().topLeft(); event->accept(); }
}
void RECFloatingBar::mouseMoveEvent(QMouseEvent *event)
{
	if (event->buttons() & Qt::LeftButton) { move(event->globalPos() - m_dragOffset); event->accept(); }
}
}
