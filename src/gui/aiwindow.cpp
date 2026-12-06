// aiwindow.cpp: Editable speech results remain explicit before burning into video. Created 2026-12-03.
#include "aiwindow.h"
#include "uiwords.h"
#include "media/inferencejob.h"
#include <stdexcept>
#include <cmath>
#include <QCloseEvent>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMediaPlayer>
#include <QPushButton>
#include <QSaveFile>
#include <QSpinBox>
#include <QSlider>
#include <QTableWidget>
#include <QTextEdit>
#include <QUuid>
#include <QVBoxLayout>
namespace rec
{
RECAiWindow::RECAiWindow(const QString &source, double duration, QWidget *parent)
	: QWidget(parent, Qt::Window), m_source(source), m_duration(duration)
{
	ConfigureMediaBackend();
	setWindowTitle(UiText("aiStudio")); resize(1000, 760);
	setObjectName("aiWindow");
	m_listener = new QMediaPlayer(this);
	auto *root = new QVBoxLayout(this); auto *sourceLabel = new QLabel(source); sourceLabel->setWordWrap(true); root->addWidget(sourceLabel);
	m_job = new RECInferenceJob(this);
	m_job->setObjectName("speechJob");
	auto *subtitleGroup = new QGroupBox(UiText("subtitleTimeline")); auto *subtitleLayout = new QVBoxLayout(subtitleGroup);
	auto *actions = new QHBoxLayout;
	m_recognize = new QPushButton(UiText("recognizeSpeech"));
	auto *load = new QPushButton(UiText("loadSrt")); auto *save = new QPushButton(UiText("saveSrt"));
	auto *apply = new QPushButton(UiText("applySubtitles")); auto *add = new QPushButton(UiText("addSubtitle")); auto *remove = new QPushButton(UiText("removeSubtitle"));
	apply->setObjectName("applySubtitlesButton"); m_recognize->setObjectName("recognizeButton");
	for (auto *button : {m_recognize, load, save, apply, add, remove}) { actions->addWidget(button); }
	subtitleLayout->addLayout(actions);
	m_table = new QTableWidget(0, 3); m_table->setObjectName("subtitleTable"); m_table->setHorizontalHeaderLabels({UiText("inPoint"), UiText("outPoint"), UiText("subtitleText")});
	m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch); subtitleLayout->addWidget(m_table); root->addWidget(subtitleGroup, 1);
	connect(add, &QPushButton::clicked, this, [this]
	{
		const int row = m_table->rowCount(); if (row >= 10000) { return; }
		const double start = row ? m_table->item(row - 1, 1)->text().toDouble() : 0;
		m_table->insertRow(row); m_table->setItem(row, 0, new QTableWidgetItem(QString::number(start, 'f', 3)));
		m_table->setItem(row, 1, new QTableWidgetItem(QString::number(qMin(m_duration, start + 2), 'f', 3)));
		m_table->setItem(row, 2, new QTableWidgetItem(UiText("newSubtitle")));
	});
	connect(remove, &QPushButton::clicked, this, [this] { if (m_table->currentRow() >= 0) { m_table->removeRow(m_table->currentRow()); } });
	connect(apply, &QPushButton::clicked, this, [this] { applySubtitles(); });
	connect(load, &QPushButton::clicked, this, [this]
	{
		const auto path = QFileDialog::getOpenFileName(this, UiText("loadSrt"), QString(), "Subtitles (*.srt)"); if (path.isEmpty()) { return; }
		try { QFile file(path); if (!file.open(QIODevice::ReadOnly) || file.size() > 4 * 1024 * 1024) { throw std::runtime_error("Cannot read subtitle file"); } setSubtitles(ParseSrt(QString::fromUtf8(file.readAll()))); }
		catch (const std::exception &error) { m_message->setText(QString::fromUtf8(error.what())); }
	});
	connect(save, &QPushButton::clicked, this, [this]
	{
		const auto path = QFileDialog::getSaveFileName(this, UiText("saveSrt"), QString(), "Subtitles (*.srt)"); if (path.isEmpty()) { return; }
		try
		{
			const auto bytes = WriteSrt(subtitles()).toUtf8();
			QFile reservation(path + ".part");
			if (QFile::exists(path) || !reservation.open(QIODevice::WriteOnly | QIODevice::NewOnly)) { throw std::runtime_error("Choose a new subtitle destination"); }
			const bool written = reservation.write(bytes) == bytes.size() && reservation.flush(); reservation.close();
			if (!written || !QFile::rename(path + ".part", path)) { QFile::remove(path + ".part"); throw std::runtime_error("Cannot publish subtitle file"); }
			m_message->setText(UiText("exportSaved") + path);
		}
		catch (const std::exception &error) { m_message->setText(QString::fromUtf8(error.what())); }
	});
	auto *narration = new QGroupBox(UiText("neuralNarration")); auto *form = new QFormLayout(narration);
	m_text = new QTextEdit; m_text->setObjectName("narrationText"); m_text->setPlaceholderText(UiText("narrationHint")); m_text->setMaximumHeight(100); form->addRow(m_text);
	m_voice = new QComboBox; m_voice->addItem(UiText("clearChinese"), "melo"); m_voice->addItem(UiText("multiChinese"), "aishell3"); form->addRow(UiText("voice"), m_voice);
	m_speaker = new QSpinBox; m_speaker->setRange(0, 0); form->addRow(UiText("speaker"), m_speaker);
	connect(m_voice, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] { m_speaker->setRange(0, m_voice->currentData() == "aishell3" ? 173 : 0); });
	m_speed = new QDoubleSpinBox; m_speed->setRange(.5, 2); m_speed->setSingleStep(.1); m_speed->setValue(1); form->addRow(UiText("speechSpeed"), m_speed);
	m_volume = new QDoubleSpinBox; m_original = new QDoubleSpinBox;
	for (auto *gain : {m_volume, m_original}) { gain->setRange(0, 2); gain->setSingleStep(.1); gain->setValue(1); }
	form->addRow(UiText("narrationGain"), m_volume); form->addRow(UiText("originalGain"), m_original);
	m_delay = new QDoubleSpinBox; m_delay->setRange(0, duration); m_delay->setDecimals(3); form->addRow(UiText("narrationOffset"), m_delay);
	m_speak = new QPushButton(UiText("generateNarration")); form->addRow(m_speak); root->addWidget(narration);
	m_speak->setObjectName("generateNarrationButton");
	auto *listen = new QPushButton(UiText("listenNarration")); form->addRow(listen);
	auto *monitor = new QSlider(Qt::Horizontal); monitor->setRange(0, 100); monitor->setValue(80);
	m_listener->setVolume(80); form->addRow(UiText("monitorVolume"), monitor);
	connect(monitor, &QSlider::valueChanged, m_listener, &QMediaPlayer::setVolume);
	auto *applyVoice = new QPushButton(UiText("applyNarration")); form->addRow(applyVoice);
	connect(listen, &QPushButton::clicked, this, [this]
	{
		if (m_narration.isEmpty()) { return; }
		if (m_listener->state() == QMediaPlayer::PlayingState) { m_listener->pause(); return; }
		m_listener->setMedia(QUrl::fromLocalFile(m_narration)); m_listener->play();
	});
	connect(applyVoice, &QPushButton::clicked, this, [this]
	{
		if (!m_narration.isEmpty() && m_narrationReady) { m_narrationReady(m_narration, m_volume->value(), m_original->value(), m_delay->value()); m_message->setText(UiText("narrationReady")); }
	});
	auto *cancel = new QPushButton(UiText("cancelExport")); root->addWidget(cancel);
	m_message = new QLabel(UiText("offlineSpeechHint")); m_message->setWordWrap(true); root->addWidget(m_message);
	connect(cancel, &QPushButton::clicked, this, [this] { m_job->cancel(); });
	connect(m_recognize, &QPushButton::clicked, this, [this]
	{
		if (m_job->isActive()) { return; } m_operation = "transcribe";
		m_recognize->setEnabled(false); m_speak->setEnabled(false); m_message->setText(UiText("recognizing"));
		m_job->start(m_operation, {{"source", m_source}, {"language", "zh"}}, m_storage.filePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + ".srt"));
	});
	connect(m_speak, &QPushButton::clicked, this, [this]
	{
		if (m_job->isActive()) { return; } m_operation = "narrate";
		m_recognize->setEnabled(false); m_speak->setEnabled(false); m_message->setText(UiText("generatingNarration"));
		m_job->start(m_operation, {{"text", m_text->toPlainText()}, {"voice", m_voice->currentData().toString()}, {"speaker", m_speaker->value()},
			{"speed", m_speed->value()}, {"volume", 1}}, m_storage.filePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + ".wav"));
	});
	m_job->m_finished = [this](bool success, const QString &message)
	{
		m_recognize->setEnabled(true); m_speak->setEnabled(true);
		if (!success) { m_message->setText(UiText("exportFailed") + message); return; }
		if (m_operation == "transcribe")
		{
			try { QFile file(message); if (!file.open(QIODevice::ReadOnly)) { throw std::runtime_error("Cannot read generated subtitles"); } setSubtitles(ParseSrt(QString::fromUtf8(file.readAll()))); applySubtitles(); }
			catch (const std::exception &error) { m_message->setText(QString::fromUtf8(error.what())); }
		}
		else { m_narration = message; if (m_narrationReady) { m_narrationReady(message, m_volume->value(), m_original->value(), m_delay->value()); } m_message->setText(UiText("narrationReady")); }
	};
}
RECAiWindow::~RECAiWindow()
{
	// Child tools must stop before the derived object's temporary workspace disappears.
	delete m_job; m_job = nullptr; m_listener->stop(); delete m_listener; m_listener = nullptr;
}
QVector<RECSubtitle> RECAiWindow::subtitles() const
{
	QVector<RECSubtitle> result;
	for (int row = 0; row < m_table->rowCount(); ++row)
	{
		bool firstValid = false; bool lastValid = false;
		const double first = m_table->item(row, 0)->text().toDouble(&firstValid); const double last = m_table->item(row, 1)->text().toDouble(&lastValid);
		if (!firstValid || !lastValid || !std::isfinite(first) || !std::isfinite(last) || first < 0 || last <= first || last > m_duration + .05) { throw std::runtime_error("Subtitle interval exceeds video"); }
		result.append(RECSubtitle{qRound64(first * 1000), qRound64(last * 1000), m_table->item(row, 2)->text()});
	}
	ParseSrt(WriteSrt(result)); return result;
}
void RECAiWindow::setSubtitles(const QVector<RECSubtitle> &subtitles)
{
	m_table->setRowCount(0);
	for (const auto &subtitle : subtitles)
	{
		const int row = m_table->rowCount(); m_table->insertRow(row);
		m_table->setItem(row, 0, new QTableWidgetItem(QString::number(subtitle.m_start / 1000.0, 'f', 3)));
		m_table->setItem(row, 1, new QTableWidgetItem(QString::number(subtitle.m_end / 1000.0, 'f', 3)));
		m_table->setItem(row, 2, new QTableWidgetItem(subtitle.m_text));
	}
}
void RECAiWindow::applySubtitles()
{
	try
	{
		const auto cues = subtitles(); const auto path = m_storage.filePath("edited.srt"); QSaveFile file(path); const auto bytes = WriteSrt(cues).toUtf8();
		if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) { throw std::runtime_error("Cannot apply edited subtitles"); }
		if (m_subtitlesReady) { m_subtitlesReady(path, cues); } m_message->setText(UiText("subtitlesApplied"));
	}
	catch (const std::exception &error) { m_message->setText(QString::fromUtf8(error.what())); }
}
void RECAiWindow::closeEvent(QCloseEvent *event) { m_job->cancel(); m_listener->stop(); event->accept(); }
}
