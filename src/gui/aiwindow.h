// aiwindow.h: Offline subtitles, timeline editing and neural narration. Created 2026-12-03.
#ifndef REC_AI_WINDOW_H
#define REC_AI_WINDOW_H
#include <functional>
#include <QTemporaryDir>
#include <QWidget>
#include "media/subtitles.h"
class QTableWidget;
class QTextEdit;
class QComboBox;
class QSpinBox;
class QDoubleSpinBox;
class QPushButton;
class QLabel;
class QCloseEvent;
class QMediaPlayer;
namespace rec
{
class RECInferenceJob;
class RECAiWindow : public QWidget
{
public:
	RECAiWindow(const QString &source, double duration, QWidget *parent);
	virtual ~RECAiWindow() override;
	std::function<void(const QString &, const QVector<RECSubtitle> &)> m_subtitlesReady;
	std::function<void(const QString &, double, double, double)> m_narrationReady;
protected:
	virtual void closeEvent(QCloseEvent *event) override;
private:
	QTemporaryDir m_storage;
	QString m_source;
	double m_duration = 0;
	QTableWidget *m_table = nullptr;
	QTextEdit *m_text = nullptr;
	QComboBox *m_voice = nullptr;
	QSpinBox *m_speaker = nullptr;
	QDoubleSpinBox *m_speed = nullptr;
	QDoubleSpinBox *m_volume = nullptr;
	QDoubleSpinBox *m_original = nullptr;
	QDoubleSpinBox *m_delay = nullptr;
	QMediaPlayer *m_listener = nullptr;
	QString m_narration;
	QLabel *m_message = nullptr;
	QPushButton *m_recognize = nullptr;
	QPushButton *m_speak = nullptr;
	RECInferenceJob *m_job = nullptr;
	QString m_operation;
	QVector<RECSubtitle> subtitles() const;
	void setSubtitles(const QVector<RECSubtitle> &subtitles);
	void applySubtitles();
};
}
#endif
