// overlaytools.cpp: Bounded ink, local camera and a recording-scoped mouse hook. Created 2026-12-03.
#include "overlaytools.h"
#include "cameratool.h"
#include "inkcanvas.h"
#include "regionselector.h"
#include "uiwords.h"
#include <cstdint>
#include <QCameraInfo>
#include <QApplication>
#include <QButtonGroup>
#include <QToolButton>
#include <QGridLayout>
#include <QDir>
#include <QEvent>
#include <QShortcut>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QPushButton>
#include <QSaveFile>
#include <QScreen>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTabWidget>
#include <QScrollArea>
#include <QVBoxLayout>
#include <Windows.h>
#include <dwmapi.h>
namespace rec
{
namespace
{
// WH_MOUSE_LL dispatches on the installing GUI thread; Win32 has no callback context argument.
RECOverlayTools *gs_hookOwner = nullptr;
LRESULT CALLBACK ObserveMouse(int code, WPARAM message, LPARAM context)
{
	if (code == HC_ACTION && (message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN) && gs_hookOwner)
	{
		const auto *event = reinterpret_cast<const MSLLHOOKSTRUCT *>(context);
		DWORD process = 0; GetWindowThreadProcessId(WindowFromPoint(event->pt), &process);
		if (process != GetCurrentProcessId()) { gs_hookOwner->handleClick(QPoint(event->pt.x, event->pt.y)); }
	}
	return CallNextHookEx(nullptr, code, message, context);
}
QRect LogicalTarget(const QRect &physical)
{
	for (auto *screen : QGuiApplication::screens())
	{
		const auto bounds = PhysicalScreenBounds(screen);
		if (bounds.isEmpty() || !bounds.contains(physical.center())) { continue; }
		const auto logical = screen->geometry();
		const double scaleX = static_cast<double>(logical.width()) / bounds.width();
		const double scaleY = static_cast<double>(logical.height()) / bounds.height();
		return QRect(logical.x() + qRound((physical.x() - bounds.x()) * scaleX), logical.y() + qRound((physical.y() - bounds.y()) * scaleY),
			qMax(1, qRound(physical.width() * scaleX)), qMax(1, qRound(physical.height() * scaleY)));
	}
	return QRect();
}
}

RECOverlayTools::RECOverlayTools() : QWidget(nullptr, Qt::Tool | Qt::WindowStaysOnTopHint), m_canvas(std::make_unique<RECInkCanvas>()),
	m_camera(std::make_unique<RECCameraTool>(m_storage.filePath("camera.png")))
{
	ConfigureMediaBackend();
	setWindowTitle(UiText("lectureTools")); setObjectName("overlayTools"); resize(480, 510);
	setStyleSheet("QWidget{background:#192735;color:#e9f0f6;} QPushButton,QComboBox,QSpinBox{background:#294152;color:#e9f0f6;padding:6px;} QCheckBox{padding:5px;} QToolButton{background:#294152;color:#e9f0f6;padding:5px;border:1px solid #466174;} QToolButton:checked{background:#26765e;border:2px solid #32d5a0;}");
	auto *root = new QVBoxLayout(this);
	m_tabs = new QTabWidget; m_tabs->setObjectName("lectureTabs"); root->addWidget(m_tabs);
	auto *inkPage = new QWidget; auto *inkLayout = new QVBoxLayout(inkPage);
	auto *hint = new QLabel(UiText("inkHint")); hint->setWordWrap(true); inkLayout->addWidget(hint);
	auto *form = new QFormLayout; inkLayout->addLayout(form); inkLayout->addStretch();
	auto *inkScroll = new QScrollArea; inkScroll->setWidgetResizable(true); inkScroll->setWidget(inkPage); inkScroll->setObjectName("annotationPage");
	m_tabs->addTab(inkScroll, UiText("annotationTools"));
	auto *cameraPage = new QWidget; auto *cameraForm = new QFormLayout(cameraPage);
	auto *cameraScroll = new QScrollArea; cameraScroll->setWidgetResizable(true); cameraScroll->setWidget(cameraPage); cameraScroll->setObjectName("cameraPage");
	m_tabs->addTab(cameraScroll, UiText("cameraTools"));
	m_drawing = new QCheckBox(UiText("drawOnScreen")); m_drawing->setObjectName("drawingCheck"); form->addRow(m_drawing);
	m_tool = new QButtonGroup(this); m_tool->setExclusive(true);
	auto *toolGrid = new QGridLayout;
	const QStringList names{"pen", "highlighter", "eraser", "rectangle", "arrow"};
	for (int index = 0; index < names.size(); ++index)
	{
		const auto name = names[index]; auto *button = new QToolButton;
		button->setText(UiText(name.toLatin1().constData())); button->setObjectName("inkTool_" + name);
		button->setProperty("inkTool", name); button->setCheckable(true); button->setMinimumHeight(32);
		button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
		m_tool->addButton(button, index); toolGrid->addWidget(button, index / 3, index % 3);
		if (!index) { button->setChecked(true); }
	}
	form->addRow(UiText("inkTool"), toolGrid);
	auto *exitDrawing = new QPushButton(UiText("finishDrawing")); exitDrawing->setObjectName("finishDrawingButton"); form->addRow(exitDrawing);
	connect(exitDrawing, &QPushButton::clicked, this, [this] { m_drawing->setChecked(false); });
	auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), this); escape->setContext(Qt::ApplicationShortcut);
	connect(escape, &QShortcut::activated, this, [this] { m_drawing->setChecked(false); });
	m_penWidth = new QSpinBox; m_penWidth->setRange(2, 128); m_penWidth->setValue(8); form->addRow(UiText("inkWidth"), m_penWidth);
	m_penColorButton = new QPushButton(UiText("chooseColor")); form->addRow(UiText("inkColor"), m_penColorButton);
	auto *inkActions = new QHBoxLayout; auto *undo = new QPushButton(UiText("undoInk")); auto *clear = new QPushButton(UiText("clearInk"));
	inkActions->addWidget(undo); inkActions->addWidget(clear); form->addRow(inkActions);
	m_clickEnabled = new QCheckBox(UiText("clickHighlight")); m_clickEnabled->setObjectName("clickHighlightCheck"); form->addRow(m_clickEnabled);
	m_clickRadius = new QSpinBox; m_clickRadius->setRange(8, 200); m_clickRadius->setValue(35); form->addRow(UiText("clickRadius"), m_clickRadius);
	m_clickColorButton = new QPushButton(UiText("chooseColor")); form->addRow(UiText("clickColor"), m_clickColorButton);
	m_devices = new QComboBox; m_devices->setObjectName("cameraDeviceCombo"); cameraForm->addRow(UiText("cameraDevice"), m_devices);
	auto *refresh = new QPushButton(UiText("refreshDevices")); cameraForm->addRow(refresh);
	m_cameraEnabled = new QCheckBox(UiText("enableCamera")); m_cameraEnabled->setObjectName("cameraEnabledCheck"); cameraForm->addRow(m_cameraEnabled);
	auto *videoSource = new QPushButton(UiText("pictureInPictureFile")); cameraForm->addRow(videoSource);
	m_cameraScale = new QSpinBox; m_cameraScale->setRange(10, 50); m_cameraScale->setValue(25); cameraForm->addRow(UiText("cameraSize"), m_cameraScale);
	m_cameraStatus = new QLabel(UiText("cameraStopped")); m_cameraStatus->setObjectName("cameraStatusLabel"); m_cameraStatus->setWordWrap(true); cameraForm->addRow(m_cameraStatus);
	m_message = new QLabel(UiText("inkHint")); m_message->setWordWrap(true); root->addWidget(m_message);
	QSettings settings;
	m_clickEnabled->setChecked(settings.value("overlay/click", false).toBool());
	m_penWidth->setValue(settings.value("overlay/penWidth", 8).toInt()); m_clickRadius->setValue(settings.value("overlay/clickRadius", 35).toInt());
	const QColor penColor(settings.value("overlay/penColor", "#ffe24a").toString()); if (penColor.isValid()) { m_penColor = penColor; }
	const QColor clickColor(settings.value("overlay/clickColor", "#32ffa8").toString()); if (clickColor.isValid()) { m_clickColor = clickColor; }
	m_cameraScale->setValue(settings.value("overlay/cameraScale", 25).toInt());
	m_flush.setSingleShot(true); m_flush.setInterval(40); connect(&m_flush, &QTimer::timeout, this, [this] { publish(); });
	m_targetTimer.setInterval(300); connect(&m_targetTimer, &QTimer::timeout, this, [this] { updateLayers(); }); m_targetTimer.start();
	m_canvas->m_changed = [this] { schedulePublish(); updateLayers(); if (m_annotationChanged) { m_annotationChanged(); } };
	m_canvas->m_finishDrawing = [this] { m_drawing->setChecked(false); };
	m_canvas->m_error = [this](const QString &message) { m_message->setText(message); };
	m_camera->m_changed = [this]
	{
		if (!m_destroying)
		{
			const bool running = m_camera->isRunning(); m_devices->setEnabled(!running);
			if (m_cameraError.isEmpty()) { m_cameraStatus->setText(UiText(m_camera->state().value("enabled").toBool() ? "cameraReady" : running ? "cameraStarting" : "cameraStopped")); }
			publish();
		}
	};
	m_camera->m_error = [this](const QString &message)
	{
		m_cameraError = message; m_cameraStatus->setText(UiText("cameraFailed") + message); m_devices->setEnabled(true); const QSignalBlocker blocker(m_cameraEnabled); m_cameraEnabled->setChecked(false);
	};
	const auto update = [this]
	{
		m_canvas->setTool(m_tool->checkedButton()->property("inkTool").toString(), m_penColor, m_penWidth->value());
		m_penColorButton->setStyleSheet("background:" + m_penColor.name() + ";color:#111;");
		m_clickColorButton->setStyleSheet("background:" + m_clickColor.name() + ";color:#111;");
		publish(); updateHook(); updateLayers(); saveSettings(); if (m_annotationChanged) { m_annotationChanged(); }
	};
	connect(m_drawing, &QCheckBox::toggled, this, [update] { update(); });
	connect(m_tool, &QButtonGroup::idClicked, this, [update] { update(); });
	connect(m_penWidth, QOverload<int>::of(&QSpinBox::valueChanged), this, [update] { update(); });
	connect(m_clickEnabled, &QCheckBox::toggled, this, [update] { update(); });
	connect(m_clickRadius, QOverload<int>::of(&QSpinBox::valueChanged), this, [update] { update(); });
	connect(m_penColorButton, &QPushButton::clicked, this, [this, update]
	{
		const auto color = QColorDialog::getColor(m_penColor, this); if (color.isValid()) { m_penColor = color; update(); }
	});
	connect(m_clickColorButton, &QPushButton::clicked, this, [this, update]
	{
		const auto color = QColorDialog::getColor(m_clickColor, this); if (color.isValid()) { m_clickColor = color; update(); }
	});
	connect(undo, &QPushButton::clicked, this, [this] { m_canvas->undo(); });
	connect(clear, &QPushButton::clicked, this, [this] { m_canvas->clear(); });
	connect(refresh, &QPushButton::clicked, this, [this] { if (!m_camera->isRunning()) { refreshDevices(); } });
	connect(m_cameraEnabled, &QCheckBox::toggled, this, [this](bool enabled)
	{
		m_cameraError.clear();
		if (!enabled) { m_camera->stop(); m_devices->setEnabled(true); m_cameraStatus->setText(UiText("cameraStopped")); return; }
		m_cameraStatus->setText(UiText("cameraStarting")); m_devices->setEnabled(false);
		m_videoSource.clear();
		if (!m_camera->startDevice(m_devices->currentData().toString()))
		{
			const QSignalBlocker blocker(m_cameraEnabled); m_cameraEnabled->setChecked(false); m_cameraStatus->setText(UiText("cameraUnavailable")); m_devices->setEnabled(true);
		}
	});
	connect(videoSource, &QPushButton::clicked, this, [this]
	{
		if (m_camera->isRunning()) { m_message->setText(UiText("stopCameraFirst")); return; }
		const auto path = QFileDialog::getOpenFileName(this, UiText("pictureInPictureFile"), QString(), "Video (*.mp4 *.mov *.mkv *.avi)");
		if (!path.isEmpty()) { m_cameraError.clear(); }
		if (!path.isEmpty() && m_camera->startFile(path)) { m_videoSource = path; const QSignalBlocker blocker(m_cameraEnabled); m_cameraEnabled->setChecked(true); }
	});
	connect(m_cameraScale, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int percent) { m_camera->setScale(percent); saveSettings(); });
	refreshDevices(); update(); m_camera->setScale(m_cameraScale->value());
	setCursor(Qt::ArrowCursor); installEventFilter(this);
}

RECOverlayTools::~RECOverlayTools()
{
	m_destroying = true; m_recording = false; updateHook(); m_targetTimer.stop(); m_flush.stop(); saveSettings();
	m_camera->m_changed = {}; m_camera->m_error = {};
}
void RECOverlayTools::openCamera()
{
	m_tabs->setCurrentIndex(1); m_message->setText(UiText("cameraHint")); show(); raise(); activateWindow();
}
void RECOverlayTools::openAnnotations()
{
	m_tabs->setCurrentIndex(0); m_message->setText(UiText("inkHint")); show(); raise(); activateWindow();
}
void RECOverlayTools::setFloatingControls(QWidget *controls)
{
	if (m_floatingControls) { m_floatingControls->removeEventFilter(this); }
	m_floatingControls = controls;
	if (m_floatingControls) { m_floatingControls->installEventFilter(this); }
	updateLayers();
}
bool RECOverlayTools::eventFilter(QObject *object, QEvent *event)
{
	if ((object == this || object == m_floatingControls.data()) &&
		(event->type() == QEvent::Move || event->type() == QEvent::Resize || event->type() == QEvent::Show || event->type() == QEvent::Hide)) { updateLayers(); }
	return QWidget::eventFilter(object, event);
}
void RECOverlayTools::undoLastStroke() { m_canvas->undo(); }
bool RECOverlayTools::hasAnnotations() const { return !m_canvas->document().isEmpty(); }
void RECOverlayTools::toggleDrawing()
{
	m_drawing->setChecked(!m_drawing->isChecked());
}
bool RECOverlayTools::isDrawing() const { return m_drawing->isChecked(); }
QString RECOverlayTools::statePath() const { return m_storage.filePath("overlay.json"); }
void RECOverlayTools::shutdown()
{
	m_recording = false; updateHook(); m_camera->stop(); m_canvas->present(QRect(), false, false);
	m_targetTimer.stop(); m_flush.stop(); hide();
}
void RECOverlayTools::saveSettings()
{
	QSettings settings; settings.setValue("overlay/click", m_clickEnabled->isChecked()); settings.setValue("overlay/penWidth", m_penWidth->value());
	settings.setValue("overlay/penColor", m_penColor.name()); settings.setValue("overlay/clickColor", m_clickColor.name());
	settings.setValue("overlay/clickRadius", m_clickRadius->value()); settings.setValue("overlay/cameraScale", m_cameraScale->value());
}
void RECOverlayTools::refreshDevices()
{
	m_devices->clear();
	for (const auto &camera : QCameraInfo::availableCameras()) { m_devices->addItem(camera.description(), camera.description()); }
	if (!m_devices->count()) { m_devices->addItem(UiText("noCamera"), QString()); }
}
void RECOverlayTools::setTarget(const QString &kind, const QString &handle, const QRect &region)
{
	m_kind = kind; m_handle = handle; m_region = region; updateLayers();
}
QRect RECOverlayTools::physicalTarget() const
{
	if (m_kind == "region") { return m_region; }
	if (m_kind == "window")
	{
		const HWND window = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(m_handle.toULongLong()));
		RECT rect{}; if (!IsWindow(window) || IsIconic(window)) { return QRect(); }
		if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &rect, sizeof(rect))) && !GetWindowRect(window, &rect)) { return QRect(); }
		return QRect(rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top);
	}
	MONITORINFO info{}; info.cbSize = sizeof(info);
	if (!GetMonitorInfoW(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &info)) { return QRect(); }
	return QRect(info.rcMonitor.left, info.rcMonitor.top, info.rcMonitor.right - info.rcMonitor.left, info.rcMonitor.bottom - info.rcMonitor.top);
}
void RECOverlayTools::updateLayers()
{
	const auto target = LogicalTarget(physicalTarget());
	const bool orderChanged = !m_canvas->isVisible() || m_canvas->geometry() != target || m_presentedDrawing != m_drawing->isChecked();
	m_presentedDrawing = m_drawing->isChecked();
	const bool visible = m_drawing->isChecked() || (m_recording && !m_canvas->document().isEmpty());
	QList<QRect> controls;
	if (isVisible()) { controls.append(frameGeometry().adjusted(-3, -3, 3, 3)); }
	if (m_floatingControls && m_floatingControls->isVisible()) { controls.append(m_floatingControls->frameGeometry().adjusted(-3, -3, 3, 3)); }
	m_canvas->setInputExclusions(controls);
	if (!m_canvas->present(target, m_drawing->isChecked(), visible))
	{
		m_message->setText(UiText("captureExclusionError")); const QSignalBlocker blocker(m_drawing); m_drawing->setChecked(false);
	}
	m_camera->setTarget(target);
	if (visible && orderChanged && !QApplication::activePopupWidget() && !QApplication::activeModalWidget())
	{
		if (isVisible()) { raise(); }
		if (m_raiseControls) { m_raiseControls(); }
	}
}
void RECOverlayTools::setRecording(bool recording)
{
	if (m_recording == recording) { return; }
	m_recording = recording; if (!recording) { m_click = QJsonObject(); m_drawing->setChecked(false); }
	updateHook(); publish(); updateLayers();
}
void RECOverlayTools::updateHook()
{
	const bool needed = m_recording && m_clickEnabled->isChecked();
	if (!needed && m_hook) { UnhookWindowsHookEx(static_cast<HHOOK>(m_hook)); m_hook = nullptr; if (gs_hookOwner == this) { gs_hookOwner = nullptr; } }
	if (needed && !m_hook)
	{
		gs_hookOwner = this; m_hook = SetWindowsHookExW(WH_MOUSE_LL, ObserveMouse, GetModuleHandleW(nullptr), 0);
		if (!m_hook) { gs_hookOwner = nullptr; m_message->setText(UiText("mouseHookFailed")); }
	}
}
void RECOverlayTools::handleClick(const QPoint &point)
{
	const auto target = physicalTarget(); if (target.isEmpty() || !target.contains(point)) { return; }
	m_click = {{"point", QJsonArray{static_cast<double>(point.x() - target.x()) / target.width(), static_cast<double>(point.y() - target.y()) / target.height()}},
		{"time_ms", static_cast<double>(GetTickCount64())}};
	schedulePublish();
}
void RECOverlayTools::schedulePublish() { if (!m_flush.isActive()) { m_flush.start(); } }
void RECOverlayTools::publish()
{
	if (m_destroying) { return; }
	auto click = m_click; click["enabled"] = m_clickEnabled->isChecked(); click["color"] = m_clickColor.name(); click["radius"] = m_clickRadius->value();
	const QJsonObject state{{"strokes", m_canvas->document()}, {"camera", m_camera->state()}, {"click", click}};
	const auto bytes = QJsonDocument(state).toJson(QJsonDocument::Compact);
	QSaveFile file(statePath());
	if (m_storage.path().isEmpty() || !QDir().mkpath(m_storage.path()) || bytes.size() > 1024 * 1024 || !file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
	{
		m_message->setText(UiText("overlaySaveFailed"));
	}
}
}
