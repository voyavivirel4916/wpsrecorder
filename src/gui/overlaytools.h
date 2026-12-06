// overlaytools.h: Lecture tools publish atomic state to the recorder worker. Created 2026-12-03.
#ifndef REC_OVERLAY_TOOLS_H
#define REC_OVERLAY_TOOLS_H
#include <functional>
#include <memory>
#include <QColor>
#include <QPointer>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTimer>
#include <QWidget>
class QCheckBox;
class QComboBox;
class QSpinBox;
class QPushButton;
class QLabel;
class QTabWidget;
class QButtonGroup;
namespace rec
{
class RECInkCanvas;
class RECCameraTool;
class RECOverlayTools : public QWidget
{
public:
	RECOverlayTools();
	virtual ~RECOverlayTools() override;
	QString statePath() const;
	void setTarget(const QString &kind, const QString &handle, const QRect &region);
	void setRecording(bool recording);
	void shutdown();
	void openCamera();
	void openAnnotations();
	void setFloatingControls(QWidget *controls);
	void undoLastStroke();
	bool hasAnnotations() const;
	void toggleDrawing();
	bool isDrawing() const;
	void handleClick(const QPoint &physicalPoint);
	std::function<void()> m_raiseControls;
	std::function<void()> m_annotationChanged;
protected:
	virtual bool eventFilter(QObject *object, QEvent *event) override;
private:
	friend struct RECOverlayToolsTestAccess;
	QTemporaryDir m_storage;
	QPointer<QWidget> m_floatingControls;
	std::unique_ptr<RECInkCanvas> m_canvas;
	std::unique_ptr<RECCameraTool> m_camera;
	QCheckBox *m_clickEnabled = nullptr;
	QCheckBox *m_drawing = nullptr;
	QCheckBox *m_cameraEnabled = nullptr;
	QButtonGroup *m_tool = nullptr;
	bool m_presentedDrawing = false;
	QComboBox *m_devices = nullptr;
	QSpinBox *m_penWidth = nullptr;
	QSpinBox *m_clickRadius = nullptr;
	QSpinBox *m_cameraScale = nullptr;
	QPushButton *m_penColorButton = nullptr;
	QPushButton *m_clickColorButton = nullptr;
	QLabel *m_message = nullptr;
	QLabel *m_cameraStatus = nullptr;
	QTabWidget *m_tabs = nullptr;
	QTimer m_flush;
	QTimer m_targetTimer;
	QColor m_penColor{"#ffe24a"};
	QColor m_clickColor{"#32ffa8"};
	QString m_kind = "primary";
	QString m_handle;
	QRect m_region;
	QJsonObject m_click;
	QString m_videoSource;
	QString m_cameraError;
	void *m_hook = nullptr;
	bool m_recording = false;
	bool m_destroying = false;
	void publish();
	void schedulePublish();
	void updateLayers();
	void updateHook();
	void refreshDevices();
	void saveSettings();
	QRect physicalTarget() const;
};
}
#endif
