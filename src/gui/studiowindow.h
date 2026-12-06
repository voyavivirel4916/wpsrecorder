// studiowindow.h: Playback and interval-based editing workbench. Created 2026-12-03.
#ifndef REC_STUDIO_WINDOW_H
#define REC_STUDIO_WINDOW_H
#include <QWidget>
#include <QString>
#include <QPointer>
#include <QTemporaryDir>
#include "media/subtitles.h"
class QMediaPlayer;
class QVideoWidget;
class QSlider;
class QLabel;
class QDoubleSpinBox;
class QTableWidget;
class QPushButton;
class QProgressBar;
class QCloseEvent;
class QKeyEvent;
class QCheckBox;
namespace rec
{
class RECExportJob;
class RECAiWindow;
class RECStudioWindow : public QWidget
{
public:
	RECStudioWindow();
	virtual ~RECStudioWindow() override;
	void openFile(const QString &path);
	bool addSegment(const QString &path, double first, double last);
	bool splitSegment(int row, double seconds);
	void startExport(const QString &output);
protected:
	virtual void closeEvent(QCloseEvent *event) override;
	virtual void keyPressEvent(QKeyEvent *event) override;
	virtual bool eventFilter(QObject *object, QEvent *event) override;
private:
	QTemporaryDir m_assets;
	QPointer<RECAiWindow> m_aiWindow;
	QString m_aiSource;
	QString m_subtitleSource;
	QString m_subtitleFile;
	QString m_voiceFile;
	QVector<RECSubtitle> m_subtitles;
	double m_voiceGain = 1;
	double m_originalGain = 1;
	double m_voiceDelay = 0;
	QPushButton *m_aiButton = nullptr;
	QCheckBox *m_burn = nullptr;
	QCheckBox *m_mix = nullptr;
	QLabel *m_subtitleLabel = nullptr;
	QMediaPlayer *m_player = nullptr;
	QVideoWidget *m_video = nullptr;
	QSlider *m_seek = nullptr;
	QLabel *m_time = nullptr;
	QLabel *m_sourceLabel = nullptr;
	QLabel *m_message = nullptr;
	QDoubleSpinBox *m_first = nullptr;
	QDoubleSpinBox *m_last = nullptr;
	QTableWidget *m_segments = nullptr;
	QPushButton *m_play = nullptr;
	QPushButton *m_export = nullptr;
	QPushButton *m_cancel = nullptr;
	QPushButton *m_openResult = nullptr;
	QProgressBar *m_progress = nullptr;
	QWidget *m_editControls = nullptr;
	QWidget *m_header = nullptr;
	QWidget *m_exportControls = nullptr;
	RECExportJob *m_job = nullptr;
	QString m_source;
	QString m_result;
	bool m_closing = false;
	void buildUi();
	void updateTime();
	void insertSegment(int row, const QString &path, double first, double last);
	void moveSegment(int direction);
	void toggleFullscreen();
	void openAi();
	void updateSubtitle();
};
}
#endif
