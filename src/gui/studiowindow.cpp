// studiowindow.cpp: Responsive preview, cuts, splitting and ordered exports. Created 2026-12-03.
#include "studiowindow.h"
#include "uiwords.h"
#include "aiwindow.h"
#include <cmath>
#include <QCloseEvent>
#include <QCheckBox>
#include <QFile>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QMediaPlayer>
#include <QMouseEvent>
#include <QProgressBar>
#include <QPushButton>
#include <QSlider>
#include <QTableWidget>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>
#include <QVideoWidget>
#include "media/exportjob.h"
namespace rec
{
namespace
{
class RECPreviewWidget : public QVideoWidget
{
public:
	explicit RECPreviewWidget(QWidget *parent) : QVideoWidget(parent) {}
	std::function<void()> m_toggle;
protected:
	virtual void keyPressEvent(QKeyEvent *event) override
	{
		if (event->key() == Qt::Key_Escape && window()->isFullScreen() && m_toggle) { m_toggle(); event->accept(); }
		else { QVideoWidget::keyPressEvent(event); }
	}
	virtual void mouseDoubleClickEvent(QMouseEvent *event) override
	{
		if (m_toggle) { m_toggle(); } event->accept();
	}
};
QString Clock(qint64 milliseconds)
{
	const auto seconds = milliseconds / 1000;
	return QString("%1:%2:%3").arg(seconds / 3600, 2, 10, QChar('0'))
		.arg(seconds / 60 % 60, 2, 10, QChar('0')).arg(seconds % 60, 2, 10, QChar('0'));
}
}

RECStudioWindow::RECStudioWindow()
{
	ConfigureMediaBackend();
	setObjectName("studioWindow");
	setWindowTitle(UiText("studioTitle"));
	resize(1180, 800);
	setMinimumSize(980, 700);
	m_player = new QMediaPlayer(this);
	m_player->setNotifyInterval(100);
	m_job = new RECExportJob(this);
	buildUi();
	m_player->setVideoOutput(m_video);
	m_player->setVolume(80);
	connect(m_player, &QMediaPlayer::durationChanged, this, [this](qint64 duration)
	{
		m_seek->setRange(0, static_cast<int>(qMin<qint64>(duration, 2147483647)));
		m_first->setMaximum(duration / 1000.0); m_last->setMaximum(duration / 1000.0);
		m_first->setValue(0); m_last->setValue(duration / 1000.0); updateTime();
		m_aiButton->setEnabled(duration > 0);
		if (duration > 0) { m_message->setText(UiText("editHint")); }
	});
	connect(m_player, &QMediaPlayer::positionChanged, this, [this](qint64 position)
	{
		if (!m_seek->isSliderDown()) { m_seek->setValue(static_cast<int>(position)); }
		updateTime(); updateSubtitle();
	});
	connect(m_player, &QMediaPlayer::stateChanged, this, [this](QMediaPlayer::State state)
	{
		m_play->setText(UiText(state == QMediaPlayer::PlayingState ? "pausePlayback" : "playPlayback"));
	});
	connect(m_player, QOverload<QMediaPlayer::Error>::of(&QMediaPlayer::error), this, [this](QMediaPlayer::Error error)
	{
		if (error != QMediaPlayer::NoError)
		{
			const auto detail = m_player->errorString().trimmed();
			m_message->setText(UiText("playbackError") + (detail.isEmpty() ? UiText("playbackUnknown").arg(static_cast<int>(error)) : detail));
		}
	});
	m_job->m_progress = [this](double value) { m_progress->setValue(static_cast<int>(value * 100)); };
	m_job->m_finished = [this](bool success, const QString &message)
	{
		m_editControls->setEnabled(true);
		m_export->setEnabled(m_segments->rowCount() > 0);
		m_cancel->setEnabled(false);
		if (success) { m_result = message; m_openResult->setEnabled(true); m_message->setText(UiText("exportSaved") + message); }
		else { m_message->setText(UiText("exportFailed") + message); }
		if (m_closing) { close(); }
	};
}

RECStudioWindow::~RECStudioWindow()
{
	delete m_aiWindow.data(); delete m_job; m_job = nullptr; m_player->stop(); delete m_player; m_player = nullptr;
}
void RECStudioWindow::buildUi()
{
	setStyleSheet("QWidget{background:#111b26;color:#e9f0f6;} QPushButton{background:#263b4b;border:1px solid #466174;border-radius:6px;padding:8px;}"
		"QPushButton:disabled{color:#718392;} QTableWidget,QDoubleSpinBox,QComboBox{background:#192735;color:#e9f0f6;}"
		"QHeaderView::section{background:#263b4b;color:#e9f0f6;padding:6px;} QGroupBox{border:1px solid #304354;margin-top:16px;padding:12px;}"
		"QProgressBar{border:1px solid #466174;text-align:center;} QProgressBar::chunk{background:#32a983;}");
	auto *root = new QVBoxLayout(this);
	root->setContentsMargins(20, 20, 20, 20);
	m_header = new QWidget;
	auto *header = new QHBoxLayout(m_header); header->setContentsMargins(0, 0, 0, 0);
	auto *open = new QPushButton(UiText("openMedia"));
	open->setObjectName("openMediaButton");
	header->addWidget(open);
	m_aiButton = new QPushButton(UiText("aiStudio")); m_aiButton->setObjectName("aiStudioButton"); m_aiButton->setEnabled(false);
	header->addWidget(m_aiButton); connect(m_aiButton, &QPushButton::clicked, this, [this] { openAi(); });
	m_sourceLabel = new QLabel(UiText("studioHint"));
	m_sourceLabel->setWordWrap(true);
	header->addWidget(m_sourceLabel, 1); root->addWidget(m_header);
	connect(open, &QPushButton::clicked, this, [this]
	{
		const auto file = QFileDialog::getOpenFileName(this, UiText("openMedia"), QString(), "Video (*.mp4 *.mov *.avi *.flv *.mkv);;All files (*)");
		if (!file.isEmpty()) { openFile(file); }
	});
	auto *preview = new RECPreviewWidget(this);
	preview->m_toggle = [this] { toggleFullscreen(); };
	m_video = preview;
	m_video->setObjectName("previewVideo");
	m_video->setMinimumHeight(230);
	m_video->installEventFilter(this);
	m_subtitleLabel = new QLabel(m_video); m_subtitleLabel->setObjectName("subtitleOverlay");
	m_subtitleLabel->setAttribute(Qt::WA_TransparentForMouseEvents); m_subtitleLabel->setAttribute(Qt::WA_NativeWindow);
	m_subtitleLabel->setAlignment(Qt::AlignCenter); m_subtitleLabel->setWordWrap(true); m_subtitleLabel->setTextFormat(Qt::PlainText);
	m_subtitleLabel->setStyleSheet("background:rgba(0,0,0,150);color:white;font:22px 'Microsoft YaHei';padding:4px;"); m_subtitleLabel->hide();
	root->addWidget(m_video, 1);
	m_seek = new QSlider(Qt::Horizontal); m_seek->setObjectName("seekSlider"); root->addWidget(m_seek);
	connect(m_seek, &QSlider::sliderMoved, this, [this](int value) { m_player->setPosition(value); });
	connect(m_seek, &QSlider::actionTriggered, this, [this](int action)
	{
		if (action != QAbstractSlider::SliderMove && action != QAbstractSlider::SliderNoAction)
		{
			m_player->setPosition(m_seek->sliderPosition());
		}
	});
	auto *transport = new QHBoxLayout;
	m_play = new QPushButton(UiText("playPlayback")); m_play->setObjectName("playButton"); transport->addWidget(m_play);
	connect(m_play, &QPushButton::clicked, this, [this]
	{
		if (m_player->state() == QMediaPlayer::PlayingState) { m_player->pause(); } else { m_player->play(); }
	});
	m_time = new QLabel("00:00:00 / 00:00:00"); transport->addWidget(m_time);
	auto *volume = new QSlider(Qt::Horizontal); volume->setObjectName("volumeSlider"); volume->setRange(0, 100); volume->setValue(80); volume->setMaximumWidth(120);
	transport->addWidget(new QLabel(UiText("volume"))); transport->addWidget(volume);
	connect(volume, &QSlider::valueChanged, m_player, &QMediaPlayer::setVolume);
	auto *rate = new QComboBox; rate->setObjectName("rateCombo");
	for (double value : {.5, .75, 1., 1.25, 1.5, 2.}) { rate->addItem(QString::number(value) + "x", value); }
	rate->setCurrentIndex(2); transport->addWidget(rate);
	connect(rate, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, rate] { m_player->setPlaybackRate(rate->currentData().toDouble()); });
	auto *fullscreen = new QPushButton(UiText("fullscreen")); transport->addWidget(fullscreen);
	fullscreen->setObjectName("fullscreenButton");
	connect(fullscreen, &QPushButton::clicked, this, [this] { toggleFullscreen(); });
	root->addLayout(transport);
	m_editControls = new QGroupBox(UiText("editSegments"));
	auto *editing = new QVBoxLayout(m_editControls);
	auto *interval = new QHBoxLayout;
	m_first = new QDoubleSpinBox; m_last = new QDoubleSpinBox;
	m_first->setObjectName("inPointSpin"); m_last->setObjectName("outPointSpin");
	for (auto *spin : {m_first, m_last}) { spin->setRange(0, 86400); spin->setDecimals(3); spin->setSuffix(" s"); }
	interval->addWidget(new QLabel(UiText("inPoint"))); interval->addWidget(m_first);
	auto *markIn = new QPushButton(UiText("markIn")); interval->addWidget(markIn);
	interval->addWidget(new QLabel(UiText("outPoint"))); interval->addWidget(m_last);
	auto *markOut = new QPushButton(UiText("markOut")); interval->addWidget(markOut);
	auto *add = new QPushButton(UiText("addRange")); add->setObjectName("addRangeButton"); interval->addWidget(add); editing->addLayout(interval);
	connect(markIn, &QPushButton::clicked, this, [this] { m_first->setValue(m_player->position() / 1000.0); });
	connect(markOut, &QPushButton::clicked, this, [this] { m_last->setValue(m_player->position() / 1000.0); });
	connect(add, &QPushButton::clicked, this, [this]
	{
		if (!addSegment(m_source, m_first->value(), m_last->value())) { m_message->setText(UiText("badInterval")); }
	});
	m_segments = new QTableWidget(0, 3); m_segments->setObjectName("segmentsTable");
	m_segments->setHorizontalHeaderLabels({UiText("source"), UiText("inPoint"), UiText("outPoint")});
	m_segments->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
	m_segments->setSelectionBehavior(QAbstractItemView::SelectRows); m_segments->setSelectionMode(QAbstractItemView::SingleSelection);
	m_segments->setMinimumHeight(125); editing->addWidget(m_segments);
	connect(m_segments, &QTableWidget::cellDoubleClicked, this, [this](int row, int column)
	{
		if (column == 0) { openFile(m_segments->item(row, 0)->data(Qt::UserRole).toString()); }
	});
	auto *order = new QHBoxLayout;
	auto *split = new QPushButton(UiText("splitAtCursor")); split->setObjectName("splitSegmentButton");
	auto *up = new QPushButton(UiText("moveUp")); auto *down = new QPushButton(UiText("moveDown"));
	auto *remove = new QPushButton(UiText("removeSegment")); remove->setObjectName("removeSegmentButton");
	for (auto *button : {split, up, down, remove}) { order->addWidget(button); }
	editing->addLayout(order); root->addWidget(m_editControls);
	connect(split, &QPushButton::clicked, this, [this]
	{
		const int row = m_segments->currentRow();
		if (row < 0 || m_segments->item(row, 0)->data(Qt::UserRole).toString() != m_source || !splitSegment(row, m_player->position() / 1000.0))
		{
			m_message->setText(UiText("splitHint"));
		}
	});
	connect(up, &QPushButton::clicked, this, [this] { moveSegment(-1); });
	connect(down, &QPushButton::clicked, this, [this] { moveSegment(1); });
	connect(remove, &QPushButton::clicked, this, [this]
	{
		if (m_segments->currentRow() >= 0) { m_segments->removeRow(m_segments->currentRow()); }
		m_export->setEnabled(m_segments->rowCount() > 0);
	});
	m_exportControls = new QWidget;
	auto *exportRow = new QHBoxLayout(m_exportControls); exportRow->setContentsMargins(0, 0, 0, 0);
	m_export = new QPushButton(UiText("exportMedia")); m_export->setObjectName("exportButton"); m_export->setEnabled(false);
	m_cancel = new QPushButton(UiText("cancelExport")); m_cancel->setObjectName("cancelExportButton"); m_cancel->setEnabled(false);
	m_openResult = new QPushButton(UiText("previewExport")); m_openResult->setEnabled(false);
	m_progress = new QProgressBar; m_progress->setObjectName("exportProgress"); m_progress->setRange(0, 100);
	exportRow->addWidget(m_export); exportRow->addWidget(m_cancel); exportRow->addWidget(m_progress, 1); exportRow->addWidget(m_openResult);
	root->addWidget(m_exportControls);
	m_message = new QLabel(UiText("editHint")); m_message->setWordWrap(true); m_message->setObjectName("studioMessage"); root->addWidget(m_message);
	auto *effects = new QHBoxLayout; m_burn = new QCheckBox(UiText("burnOnExport")); m_mix = new QCheckBox(UiText("mixOnExport"));
	m_burn->setObjectName("burnSubtitles"); m_mix->setObjectName("mixNarration"); m_burn->setEnabled(false); m_mix->setEnabled(false);
	effects->addWidget(m_burn); effects->addWidget(m_mix); effects->addStretch(); root->addLayout(effects);
	connect(m_cancel, &QPushButton::clicked, this, [this] { m_job->cancel(); });
	connect(m_openResult, &QPushButton::clicked, this, [this] { openFile(m_result); });
	connect(m_export, &QPushButton::clicked, this, [this]
	{
		const auto output = QFileDialog::getSaveFileName(this, UiText("exportMedia"), QString(), "MP4 (*.mp4);;MOV (*.mov);;AVI (*.avi);;FLV (*.flv);;WAV (*.wav)");
		if (!output.isEmpty()) { startExport(QFileInfo(output).suffix().isEmpty() ? output + ".mp4" : output); }
	});
}

void RECStudioWindow::openFile(const QString &path)
{
	if (!QFileInfo(path).isFile()) { m_message->setText(UiText("missingMedia")); return; }
	m_aiButton->setEnabled(false);
	m_message->setText(UiText("loadingMedia"));
	m_source = QFileInfo(path).absoluteFilePath();
	m_sourceLabel->setText(m_source);
	m_player->setMedia(QUrl::fromLocalFile(m_source));
	m_player->play();
}

void RECStudioWindow::updateTime() { m_time->setText(Clock(m_player->position()) + " / " + Clock(m_player->duration())); }

void RECStudioWindow::insertSegment(int row, const QString &path, double first, double last)
{
	m_segments->insertRow(row);
	auto *source = new QTableWidgetItem(QFileInfo(path).fileName());
	source->setData(Qt::UserRole, QFileInfo(path).absoluteFilePath()); source->setToolTip(path); source->setFlags(source->flags() & ~Qt::ItemIsEditable);
	m_segments->setItem(row, 0, source);
	m_segments->setItem(row, 1, new QTableWidgetItem(QString::number(first, 'f', 3)));
	m_segments->setItem(row, 2, new QTableWidgetItem(QString::number(last, 'f', 3)));
	m_export->setEnabled(true);
}

bool RECStudioWindow::addSegment(const QString &path, double first, double last)
{
	if (m_job->isActive() || m_segments->rowCount() >= 32 || !QFileInfo(path).isFile()
		|| !std::isfinite(first) || !std::isfinite(last) || first < 0 || last <= first || last > 86400) { return false; }
	insertSegment(m_segments->rowCount(), path, first, last); return true;
}

bool RECStudioWindow::splitSegment(int row, double seconds)
{
	if (m_job->isActive() || row < 0 || row >= m_segments->rowCount() || m_segments->rowCount() >= 32 || !std::isfinite(seconds)) { return false; }
	const double first = m_segments->item(row, 1)->text().toDouble();
	const double last = m_segments->item(row, 2)->text().toDouble();
	if (seconds <= first || seconds >= last) { return false; }
	const auto source = m_segments->item(row, 0)->data(Qt::UserRole).toString();
	m_segments->item(row, 2)->setText(QString::number(seconds, 'f', 3));
	insertSegment(row + 1, source, seconds, last); return true;
}

void RECStudioWindow::moveSegment(int direction)
{
	const int row = m_segments->currentRow();
	const int target = row + direction;
	if (row < 0 || target < 0 || target >= m_segments->rowCount()) { return; }
	for (int column = 0; column < 3; ++column)
	{
		auto *first = m_segments->takeItem(row, column); auto *second = m_segments->takeItem(target, column);
		m_segments->setItem(row, column, second); m_segments->setItem(target, column, first);
	}
	m_segments->selectRow(target);
}

void RECStudioWindow::startExport(const QString &output)
{
	if (m_job->isActive()) { return; }
	QJsonArray segments;
	for (int row = 0; row < m_segments->rowCount(); ++row)
	{
		bool firstValid = false; bool lastValid = false;
		const double first = m_segments->item(row, 1)->text().toDouble(&firstValid);
		const double last = m_segments->item(row, 2)->text().toDouble(&lastValid);
		if (!firstValid || !lastValid) { m_message->setText(UiText("badInterval")); return; }
		segments.append(QJsonObject{{"source", m_segments->item(row, 0)->data(Qt::UserRole).toString()}, {"in_sec", first}, {"out_sec", last}});
	}
	m_progress->setValue(0); m_editControls->setEnabled(false); m_export->setEnabled(false); m_cancel->setEnabled(true);
	m_message->setText(UiText("exporting"));
	QJsonObject project{{"segments", segments}, {"width", 1920}, {"height", 1080}, {"fps", 30}, {"bitrate_kbps", 6000}};
	if (m_burn->isChecked()) { project["subtitle_file"] = m_subtitleFile; project["subtitle_source"] = m_subtitleSource; }
	if (m_mix->isChecked()) { project["narration_file"] = m_voiceFile; project["narration_gain"] = m_voiceGain; project["original_gain"] = m_originalGain; project["narration_offset_sec"] = m_voiceDelay; }
	m_job->start(project, output);
}

void RECStudioWindow::openAi()
{
	if (m_source.isEmpty() || m_player->duration() <= 0 || m_job->isActive()) { return; }
	if (m_aiWindow && m_aiSource != m_source) { delete m_aiWindow.data(); }
	if (!m_aiWindow)
	{
		m_aiSource = m_source; m_aiWindow = new RECAiWindow(m_source, m_player->duration() / 1000.0, this);
		const auto source = m_source;
		m_aiWindow->m_subtitlesReady = [this, source](const QString &path, const QVector<RECSubtitle> &cues)
		{
			const auto copy = m_assets.filePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + ".srt");
			if (!QFile::copy(path, copy)) { m_message->setText(UiText("assetCopyError")); return; }
			m_subtitleFile = copy; m_subtitleSource = source; m_subtitles = cues;
			m_burn->setEnabled(true); m_burn->setChecked(!cues.isEmpty()); updateSubtitle();
		};
		m_aiWindow->m_narrationReady = [this](const QString &path, double voice, double original, double delay)
		{
			const auto copy = m_assets.filePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + ".wav");
			if (!QFile::copy(path, copy)) { m_message->setText(UiText("assetCopyError")); return; }
			m_voiceFile = copy; m_voiceGain = voice; m_originalGain = original; m_voiceDelay = delay;
			m_mix->setEnabled(true); m_mix->setChecked(true);
		};
	}
	m_aiWindow->show(); m_aiWindow->raise(); m_aiWindow->activateWindow();
}

void RECStudioWindow::updateSubtitle()
{
	const auto text = m_source == m_subtitleSource ? SubtitleAt(m_subtitles, m_player->position()) : QString();
	m_subtitleLabel->setText(text); const int height = qMin(100, m_video->height() / 3);
	m_subtitleLabel->setGeometry(12, m_video->height() - height - 15, qMax(1, m_video->width() - 24), height);
	m_subtitleLabel->setVisible(!text.isEmpty()); m_subtitleLabel->raise();
}

bool RECStudioWindow::eventFilter(QObject *object, QEvent *event)
{
	if (object == m_video && event->type() == QEvent::Resize) { updateSubtitle(); }
	return QWidget::eventFilter(object, event);
}

void RECStudioWindow::closeEvent(QCloseEvent *event)
{
	if (m_job->isActive()) { m_closing = true; m_job->cancel(); event->ignore(); return; }
	m_player->stop(); event->accept();
}

void RECStudioWindow::toggleFullscreen()
{
	const bool expand = !isFullScreen();
	m_header->setVisible(!expand); m_editControls->setVisible(!expand);
	m_exportControls->setVisible(!expand); m_message->setVisible(!expand);
	if (expand) { showFullScreen(); } else { showNormal(); }
}

void RECStudioWindow::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Escape && isFullScreen()) { toggleFullscreen(); event->accept(); }
	else { QWidget::keyPressEvent(event); }
}
}
