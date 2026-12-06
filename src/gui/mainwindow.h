// mainwindow.h: Asynchronous desktop recording controls. Created 2026-12-02.
#ifndef REC_MAIN_WINDOW_H
#define REC_MAIN_WINDOW_H
#include <QWidget>
#include <QJsonObject>
#include <QTimer>
#include <QStringList>
#include <memory>
class QComboBox;
class QSpinBox;
class QLineEdit;
class QLabel;
class QPushButton;
class QCloseEvent;
namespace rec
{
class RECFloatingBar;
class RECOverlayTools;
class RECMainWindow : public QWidget
{
public:
	RECMainWindow();
	explicit RECMainWindow(const QString &cliPath);
	virtual ~RECMainWindow() override;
protected:
	virtual void closeEvent(QCloseEvent *event) override;
private:
	QComboBox *m_resolution = nullptr;
	QSpinBox *m_fps = nullptr;
	QSpinBox *m_bitrate = nullptr;
	QComboBox *m_audio = nullptr;
	QComboBox *m_countdown = nullptr;
	QComboBox *m_target = nullptr;
	QPushButton *m_selectTarget = nullptr;
	QPushButton *m_snapshot = nullptr;
	QPushButton *m_openSnapshot = nullptr;
	QLabel *m_targetLabel = nullptr;
	QLabel *m_snapshotLabel = nullptr;
	QLineEdit *m_directory = nullptr;
	QLabel *m_state = nullptr;
	QLabel *m_clock = nullptr;
	QLabel *m_metrics = nullptr;
	QLabel *m_message = nullptr;
	QLabel *m_file = nullptr;
	QPushButton *m_resetTimer = nullptr;
	bool m_resetDisplay = false;
	QPushButton *m_start = nullptr;
	QPushButton *m_pause = nullptr;
	QPushButton *m_stop = nullptr;
	QPushButton *m_browse = nullptr;
	QPushButton *m_open = nullptr;
	QPushButton *m_reveal = nullptr;
	QPushButton *m_audioCheck = nullptr;
	QPushButton *m_guide = nullptr;
	QTimer m_pollTimer;
	QTimer m_countTimer;
	bool m_active = false;
	bool m_paused = false;
	bool m_busy = false;
	bool m_polling = false;
	bool m_exitAfterStop = false;
	int m_countRemaining = 0;
	int m_generation = 0;
	QString m_lastFile;
	QString m_cliPath;
	QString m_windowHandle;
	QString m_windowTitle;
	QRect m_region;
	QString m_snapshotFile;
	QString m_currentOutput;
	std::unique_ptr<RECFloatingBar> m_floating;
	std::unique_ptr<RECOverlayTools> m_tools;
	void buildUi();
	void loadSettings();
	void saveSettings();
	void updateControls();
	void beginCountdown();
	void startRecording();
	void sendCommand(const QStringList &arguments, bool control);
	void applyStatus(const QJsonObject &status);
	void showAudioInfo(const QJsonObject &status);
	void finishClose();
	void selectTarget();
	void chooseWindow(const QJsonObject &status);
	QStringList targetArguments() const;
	void updateTargetLabel();
};
}
#endif
