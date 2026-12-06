// mainwindow.cpp: Native UI, persistent settings and async CLI bridge. Created 2026-12-02.
#include "mainwindow.h"
#include "regionselector.h"
#include "studiowindow.h"
#include "floatingbar.h"
#include "overlaytools.h"
#include "uiwords.h"
#include <QCloseEvent>
#include <QApplication>
#include <QDialogButtonBox>
#include <QListWidget>
#include <QScreen>
#include <QWindow>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QStandardPaths>
#include <QUrl>
#include <QVBoxLayout>

namespace rec
{
namespace
{
QString Text(const char *key)
{
	static const QJsonObject texts = []
	{
		QFile file(QCoreApplication::applicationDirPath() + "/ui_zh_CN.json");
		if (!file.open(QIODevice::ReadOnly)) { return QJsonObject{}; }
		return QJsonDocument::fromJson(file.readAll()).object();
	}();
	return texts.value(key).toString(QString::fromLatin1(key));
}

QString FormatTime(double seconds)
{
	const auto total = static_cast<qint64>(seconds);
	return QString("%1:%2:%3").arg(total / 3600, 2, 10, QChar('0'))
		.arg(total / 60 % 60, 2, 10, QChar('0')).arg(total % 60, 2, 10, QChar('0'));
}
}

RECMainWindow::RECMainWindow() : RECMainWindow(QCoreApplication::applicationDirPath() + "/wpsrecorder_cli.exe") {}

RECMainWindow::RECMainWindow(const QString &cliPath) : m_cliPath(cliPath)
{
	ConfigureMediaBackend();
	m_floating = std::make_unique<RECFloatingBar>();
	m_tools = std::make_unique<RECOverlayTools>();
	m_tools->m_raiseControls = [this] { if (m_active) { m_floating->raise(); } };
	m_floating->m_command = [this](const QString &command) { sendCommand({command}, true); };
	m_floating->m_annotate = [this] { updateTargetLabel(); m_tools->toggleDrawing(); updateControls(); };
	m_tools->setFloatingControls(m_floating.get());
	m_tools->m_annotationChanged = [this]
	{
		if (m_clock) { m_floating->updateState(m_clock->text(), m_paused, m_busy, m_tools->isDrawing(), m_tools->hasAnnotations()); }
	};
	m_floating->m_undo = [this] { m_tools->undoLastStroke(); };
	m_floating->m_snapshot = [this] { m_snapshot->click(); };
	setObjectName("recorderWindow");
	setWindowTitle(Text("title"));
	resize(980, 760);
	setMinimumSize(860, 700);
	buildUi();
	loadSettings();
	connect(&m_pollTimer, &QTimer::timeout, this, [this] { if (!m_busy && !m_polling && !m_countTimer.isActive()) { sendCommand({"--status"}, false); } });
	m_pollTimer.start(500);
	connect(&m_countTimer, &QTimer::timeout, this, [this]
	{
		--m_countRemaining;
		if (!m_countRemaining) { m_countTimer.stop(); startRecording(); }
		else { m_clock->setText(QString::number(m_countRemaining)); }
	});
	updateControls();
}
RECMainWindow::~RECMainWindow() = default;

void RECMainWindow::buildUi()
{
	setStyleSheet("QWidget{background:#111b26;color:#e9f0f6;} QGroupBox{background:#192735;border:1px solid #304354;border-radius:12px;margin-top:14px;padding:18px;}"
		"QGroupBox::title{subcontrol-origin:margin;left:18px;padding:0 6px;} QComboBox,QSpinBox,QLineEdit{background:#0e1822;border:1px solid #3c5265;border-radius:6px;padding:7px;min-height:22px;}"
		"QPushButton{background:#263b4b;border:1px solid #466174;border-radius:7px;padding:10px 16px;} QPushButton:hover{background:#345164;} QPushButton:disabled{color:#718392;background:#1c2a36;border-color:#2d3c49;}"
		"QPushButton#recordButton{background:#32d5a0;color:#08261d;font-weight:600;border:none;} QPushButton#recordButton:disabled{background:#244b43;color:#7d9e94;}"
		"QPushButton#stopButton{border-color:#a65562;color:#ffb1bd;} QLabel#statusLabel{color:#52dcb0;font-weight:600;} QLabel#messageLabel{color:#a8b9c8;} ");
	auto *root = new QVBoxLayout(this);
	root->setContentsMargins(28, 24, 28, 24);
	root->setSpacing(14);
	auto *title = new QLabel(Text("title"));
	title->setStyleSheet("font-size:27px;font-weight:600;");
	root->addWidget(title);
	auto *body = new QHBoxLayout;
	body->setSpacing(20);
	auto *settings = new QGroupBox(Text("settings"));
	auto *form = new QFormLayout(settings);
	form->setSpacing(12);
	m_target = new QComboBox;
	m_target->setObjectName("targetCombo");
	m_target->addItem(Text("primary"), "primary");
	m_target->addItem(Text("windowTarget"), "window");
	m_target->addItem(Text("regionTarget"), "region");
	form->addRow(Text("target"), m_target);
	m_selectTarget = new QPushButton(Text("selectTarget"));
	m_selectTarget->setObjectName("selectTargetButton");
	m_targetLabel = new QLabel;
	m_targetLabel->setWordWrap(true);
	auto *targetRow = new QHBoxLayout;
	targetRow->addWidget(m_selectTarget);
	targetRow->addWidget(m_targetLabel, 1);
	form->addRow(QString(), targetRow);
	connect(m_selectTarget, &QPushButton::clicked, this, [this] { selectTarget(); });
	connect(m_target, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] { updateTargetLabel(); updateControls(); });
	m_resolution = new QComboBox;
	m_resolution->setObjectName("resolutionCombo");
	m_resolution->addItems({"1920x1080", "1280x720", "960x540", "640x360"});
	form->addRow(Text("resolution"), m_resolution);
	m_fps = new QSpinBox;
	m_fps->setObjectName("fpsSpin");
	m_fps->setRange(1, 60);
	m_fps->setSuffix(" FPS");
	form->addRow(Text("fps"), m_fps);
	m_bitrate = new QSpinBox;
	m_bitrate->setObjectName("bitrateSpin");
	m_bitrate->setRange(100, 100000);
	m_bitrate->setSingleStep(500);
	form->addRow(Text("bitrate"), m_bitrate);
	m_audio = new QComboBox;
	m_audio->setObjectName("audioCombo");
	for (const auto &mode : QStringList{"none", "mic", "system", "mix"}) { m_audio->addItem(Text(mode.toLatin1().constData()), mode); }
	form->addRow(Text("audio"), m_audio);
	m_countdown = new QComboBox;
	m_countdown->setObjectName("countdownCombo");
	m_countdown->addItem(Text("noCountdown"), 0);
	m_countdown->addItem(Text("threeSeconds"), 3);
	m_countdown->addItem(Text("fiveSeconds"), 5);
	form->addRow(Text("countdown"), m_countdown);
	m_directory = new QLineEdit;
	m_directory->setObjectName("directoryEdit");
	form->addRow(Text("directory"), m_directory);
	m_browse = new QPushButton(Text("browse"));
	form->addRow(QString(), m_browse);
	connect(m_browse, &QPushButton::clicked, this, [this]
	{
		const auto directory = QFileDialog::getExistingDirectory(this, Text("browse"), m_directory->text());
		if (!directory.isEmpty()) { m_directory->setText(directory); }
	});
	body->addWidget(settings, 1);
	auto *recording = new QGroupBox(Text("title"));
	auto *actions = new QVBoxLayout(recording);
	actions->setSpacing(16);
	m_state = new QLabel(Text("idle"));
	m_state->setObjectName("statusLabel");
	m_state->setAlignment(Qt::AlignCenter);
	actions->addWidget(m_state);
	m_clock = new QLabel("00:00:00");
	m_clock->setObjectName("clockLabel");
	m_clock->setStyleSheet("font-family:Consolas;font-size:42px;background:transparent;");
	m_clock->setAlignment(Qt::AlignCenter);
	auto *clockRow = new QHBoxLayout;
	clockRow->addWidget(m_clock, 1);
	m_resetTimer = new QPushButton(Text("resetTimer"));
	m_resetTimer->setObjectName("resetTimerButton");
	clockRow->addWidget(m_resetTimer);
	actions->addLayout(clockRow);
	connect(m_resetTimer, &QPushButton::clicked, this, [this]
	{
		if (m_active || m_busy || m_countTimer.isActive()) { return; }
		++m_generation; m_resetDisplay = true;
		m_clock->setText("00:00:00"); m_metrics->clear();
		m_state->setText(Text("idle")); m_message->setText(Text("readyHint"));
	});
	m_metrics = new QLabel;
	m_metrics->setObjectName("metricsLabel");
	m_metrics->setAlignment(Qt::AlignCenter);
	m_metrics->setStyleSheet("color:#a8b9c8;font-size:11px;");
	actions->addWidget(m_metrics);
	m_start = new QPushButton(Text("start"));
	m_start->setObjectName("recordButton");
	m_start->setMinimumHeight(30);
	actions->addWidget(m_start);
	auto *transport = new QHBoxLayout;
	m_pause = new QPushButton(Text("pause"));
	m_pause->setObjectName("pauseButton");
	m_stop = new QPushButton(Text("stop"));
	m_stop->setObjectName("stopButton");
	transport->addWidget(m_pause);
	transport->addWidget(m_stop);
	actions->addLayout(transport);
	auto *audioCheck = new QPushButton(Text("audioCheck"));
	m_audioCheck = audioCheck;
	audioCheck->setObjectName("audioCheckButton");
	actions->addWidget(audioCheck);
	connect(audioCheck, &QPushButton::clicked, this, [this] { if (!m_busy) { sendCommand({"--audio-diagnostics"}, true); } });
	auto *guide = new QPushButton(Text("audioGuide"));
	m_guide = guide;
	actions->addWidget(guide);
	connect(guide, &QPushButton::clicked, this, [this] { QMessageBox::information(this, Text("audioGuide"), Text("audioGuideBody")); });
	m_snapshot = new QPushButton(Text("screenshot"));
	m_snapshot->setObjectName("screenshotButton");
	auto *inkTools = new QPushButton(Text("annotationTools")); inkTools->setObjectName("annotationToolsButton");
	auto *cameraTools = new QPushButton(Text("cameraTools")); cameraTools->setObjectName("cameraToolsButton");
	actions->addWidget(m_snapshot);
	auto *toolRow = new QHBoxLayout; toolRow->addWidget(inkTools); toolRow->addWidget(cameraTools); actions->addLayout(toolRow);
	connect(inkTools, &QPushButton::clicked, this, [this] { updateTargetLabel(); m_tools->openAnnotations(); });
	connect(cameraTools, &QPushButton::clicked, this, [this] { updateTargetLabel(); m_tools->openCamera(); });
	connect(m_snapshot, &QPushButton::clicked, this, [this]
	{
		if (!QDir().mkpath(m_directory->text())) { m_message->setText(Text("badDirectory")); return; }
		const auto path = QDir(m_directory->text()).filePath("screenshot-" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz") + ".png");
		sendCommand(QStringList{"--screenshot", "--output", path} + targetArguments(), true);
	});
	actions->addStretch();
	body->addWidget(recording, 1);
	root->addLayout(body, 1);
	m_message = new QLabel(Text("readyHint"));
	m_message->setObjectName("messageLabel");
	m_message->setWordWrap(true);
	root->addWidget(m_message);
	auto *fileRow = new QHBoxLayout;
	m_file = new QLabel(Text("noFile"));
	m_file->setObjectName("fileLabel");
	m_file->setWordWrap(true);
	m_file->setTextInteractionFlags(Qt::TextSelectableByMouse);
	fileRow->addWidget(m_file, 1);
	m_open = new QPushButton(Text("open"));
	m_reveal = new QPushButton(Text("reveal"));
	fileRow->addWidget(m_open);
	fileRow->addWidget(m_reveal);
	auto *studio = new QPushButton(Text("studioTitle"));
	studio->setObjectName("studioButton");
	fileRow->addWidget(studio);
	connect(studio, &QPushButton::clicked, this, [this]
	{
		auto *window = new RECStudioWindow;
		window->setAttribute(Qt::WA_DeleteOnClose);
		window->show();
		if (QFileInfo::exists(m_lastFile)) { window->openFile(m_lastFile); }
	});
	root->addLayout(fileRow);
	auto *snapshotRow = new QHBoxLayout;
	m_snapshotLabel = new QLabel(Text("noScreenshot"));
	m_snapshotLabel->setWordWrap(true);
	snapshotRow->addWidget(m_snapshotLabel, 1);
	m_openSnapshot = new QPushButton(Text("openScreenshot"));
	m_openSnapshot->setObjectName("openScreenshotButton");
	snapshotRow->addWidget(m_openSnapshot);
	root->addLayout(snapshotRow);
	connect(m_openSnapshot, &QPushButton::clicked, this, [this] { QDesktopServices::openUrl(QUrl::fromLocalFile(m_snapshotFile)); });
	connect(m_start, &QPushButton::clicked, this, [this] { beginCountdown(); });
	connect(m_pause, &QPushButton::clicked, this, [this] { sendCommand({m_paused ? "--resume" : "--pause"}, true); });
	connect(m_stop, &QPushButton::clicked, this, [this]
	{
		if (m_countTimer.isActive()) { m_countTimer.stop(); m_state->setText(Text("idle")); m_clock->setText("00:00:00"); updateControls(); }
		else { m_state->setText(Text("saving")); sendCommand({"--stop"}, true); }
	});
	connect(m_open, &QPushButton::clicked, studio, &QPushButton::click);
	connect(m_reveal, &QPushButton::clicked, this, [this] { QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(m_lastFile).absolutePath())); });
}

void RECMainWindow::loadSettings()
{
	QSettings settings;
	m_resolution->setCurrentIndex(qBound(0, settings.value("resolution", 0).toInt(), m_resolution->count() - 1));
	m_fps->setValue(settings.value("fps", 30).toInt());
	m_bitrate->setValue(settings.value("bitrate", 6000).toInt());
	m_audio->setCurrentIndex(qBound(0, settings.value("audio", 0).toInt(), m_audio->count() - 1));
	m_countdown->setCurrentIndex(qBound(0, settings.value("countdown", 1).toInt(), m_countdown->count() - 1));
	m_directory->setText(settings.value("directory", QStandardPaths::writableLocation(QStandardPaths::MoviesLocation) + "/WPSRecorder").toString());
	m_lastFile = settings.value("lastFile").toString();
	m_target->setCurrentIndex(qBound(0, settings.value("target", 0).toInt(), 2));
	m_region = settings.value("region").toRect();
	m_snapshotFile = settings.value("snapshotFile").toString();
	if (!m_snapshotFile.isEmpty()) { m_snapshotLabel->setText(m_snapshotFile); }
	updateTargetLabel();
	if (!m_lastFile.isEmpty()) { m_file->setText(m_lastFile); }
}

void RECMainWindow::saveSettings()
{
	QSettings settings;
	settings.setValue("resolution", m_resolution->currentIndex());
	settings.setValue("fps", m_fps->value());
	settings.setValue("bitrate", m_bitrate->value());
	settings.setValue("audio", m_audio->currentIndex());
	settings.setValue("countdown", m_countdown->currentIndex());
	settings.setValue("directory", m_directory->text());
	settings.setValue("lastFile", m_lastFile);
	settings.setValue("target", m_target->currentIndex());
	settings.setValue("region", m_region);
	settings.setValue("snapshotFile", m_snapshotFile);
}

void RECMainWindow::updateControls()
{
	m_floating->updateState(m_clock->text(), m_paused, m_busy, m_tools->isDrawing(), m_tools->hasAnnotations());
	m_floating->setVisible(m_active);
	m_tools->setRecording(m_active);
	const bool counting = m_countTimer.isActive();
	const bool editable = !m_active && !m_busy && !counting;
	for (auto *widget : QList<QWidget *>{m_resolution, m_fps, m_bitrate, m_audio, m_countdown, m_directory, m_browse, m_start, m_target, m_selectTarget}) { widget->setEnabled(editable); }
	const bool targetValid = m_target->currentIndex() == 0 || (m_target->currentIndex() == 1 && !m_windowHandle.isEmpty())
		|| (m_target->currentIndex() == 2 && !m_region.isEmpty());
	m_selectTarget->setEnabled(editable && m_target->currentIndex() != 0);
	m_start->setEnabled(editable && targetValid);
	m_resetTimer->setEnabled(editable);
	m_snapshot->setEnabled(!counting && !m_busy && targetValid);
	m_openSnapshot->setEnabled(QFileInfo::exists(m_snapshotFile));
	m_pause->setEnabled(m_active && !m_busy);
	m_pause->setText(Text(m_paused ? "resume" : "pause"));
	m_stop->setEnabled((m_active && !m_busy) || counting);
	m_stop->setText(Text(counting ? "cancelCountdown" : "stop"));
	m_audioCheck->setEnabled(!counting && !m_busy);
	m_guide->setEnabled(!counting && !m_busy);
	const bool exists = QFileInfo::exists(m_lastFile);
	m_open->setEnabled(exists);
	m_reveal->setEnabled(exists);
}

void RECMainWindow::beginCountdown()
{
	if (m_busy || m_active) { return; }
	if (m_directory->text().trimmed().isEmpty() || !QDir().mkpath(m_directory->text())) { m_message->setText(Text("badDirectory")); return; }
	saveSettings();
	m_countRemaining = m_countdown->currentData().toInt();
	if (!m_countRemaining) { startRecording(); return; }
	m_state->setText(Text("counting"));
	m_clock->setText(QString::number(m_countRemaining));
	m_countTimer.start(1000);
	updateControls();
}

void RECMainWindow::startRecording()
{
	m_resetDisplay = false;
	m_state->setText(Text("starting"));
	m_clock->setText("00:00:00");
	const auto output = QDir(m_directory->text()).filePath("recording-" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz") + ".mp4");
	sendCommand(QStringList{"--start", "--output", output, "--res", m_resolution->currentText(), "--fps", QString::number(m_fps->value()),
		"--bitrate", QString::number(m_bitrate->value()), "--audio", m_audio->currentData().toString()} + targetArguments(), true);
}

void RECMainWindow::sendCommand(const QStringList &arguments, bool control)
{
	if (control && m_busy) { return; }
	const auto cli = m_cliPath;
	if (!QFileInfo::exists(cli))
	{
		m_state->setText(Text(m_active ? "recording" : "idle"));
		if (!m_active) { m_clock->setText("00:00:00"); }
		m_message->setText(Text("missingCli"));
		updateControls();
		return;
	}
	if (control) { ++m_generation; m_busy = true; m_message->setText(Text("busyHint")); }
	else { m_polling = true; }
	updateControls();
	auto *process = new QProcess(this);
	process->setProperty("handled", false);
	const auto generation = m_generation;
	const auto complete = [this, process, control, arguments, generation](bool success, const QString &failure)
	{
		if (process->property("handled").toBool()) { return; }
		process->setProperty("handled", true);
		if (control) { m_busy = false; } else { m_polling = false; }
		if (!control && (m_busy || generation != m_generation)) { process->deleteLater(); return; }
		if (success)
		{
			QJsonParseError error{};
			const auto document = QJsonDocument::fromJson(process->readAllStandardOutput().trimmed(), &error);
			if (error.error == QJsonParseError::NoError && document.isObject())
			{
				if (arguments.first() == "--audio-diagnostics") { showAudioInfo(document.object()); }
				else if (arguments.first() == "--list-windows") { chooseWindow(document.object()); }
				else if (arguments.first() == "--screenshot")
				{
					m_snapshotFile = document.object().value("output").toString();
					m_snapshotLabel->setText(m_snapshotFile);
					m_message->setText(Text("screenshotSaved"));
					saveSettings();
				}
				else { applyStatus(document.object()); }
			}
			else { m_message->setText(Text("invalidReply")); }
		}
		else if (control) { m_exitAfterStop = false; m_message->setText(Text("error") + ": " + failure); m_state->setText(Text(m_active ? "recording" : "idle")); }
		updateControls();
		process->deleteLater();
		if (m_exitAfterStop && !m_busy) { finishClose(); }
	};
	connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
		[process, complete](int code, QProcess::ExitStatus status) { complete(code == 0 && status == QProcess::NormalExit, QString::fromUtf8(process->readAllStandardError()).trimmed()); });
	connect(process, &QProcess::errorOccurred, this, [process, complete](QProcess::ProcessError error)
	{
		if (error == QProcess::FailedToStart) { complete(false, process->errorString()); }
	});
	QTimer::singleShot(35000, process, [process, complete]
	{
		if (!process->property("handled").toBool()) { process->kill(); complete(false, Text("timeout")); }
	});
	process->start(cli, arguments);
}

void RECMainWindow::applyStatus(const QJsonObject &status)
{
	if (m_countTimer.isActive()) { return; }
	const bool wasActive = m_active;
	m_active = status.value("state").toString() == "recording";
	m_paused = status.value("paused").toBool();
	if (m_active) { m_resetDisplay = false; }
	else if (m_resetDisplay) { return; }
	if (m_active)
	{
		m_currentOutput = status.value("output").toString();
		m_state->setText(Text(m_paused ? "paused" : "recording"));
		m_clock->setText(FormatTime(status.value("duration_sec").toDouble()));
		m_metrics->setText(Text("metrics").arg(status.value("avg_fps").toDouble(), 0, 'f', 1)
			.arg(status.value("mem_mb").toDouble(), 0, 'f', 0).arg(status.value("cpu_pct").toDouble(), 0, 'f', 1));
		m_message->setText(Text(m_paused ? "paused" : "recording"));
	}
	else if (status.value("done").toBool() && QFileInfo::exists(status.value("output").toString()))
	{
		m_lastFile = status.value("output").toString();
		m_file->setText(m_lastFile);
		m_state->setText(Text("saved"));
		m_clock->setText(FormatTime(status.value("duration_sec").toDouble()));
		m_message->setText(status.value("stop_reason").toString().isEmpty() ? Text("savedHint")
			: Text("savedHint") + " / " + Text(status.value("stop_reason").toString().toLatin1().constData()));
		saveSettings();
	}
	else if (wasActive)
	{
		if (!m_currentOutput.isEmpty() && QFileInfo::exists(m_currentOutput) && !QFileInfo::exists(m_currentOutput + ".part"))
		{
			m_lastFile = m_currentOutput;
			m_file->setText(m_lastFile);
			m_state->setText(Text("saved"));
			m_message->setText(Text("savedHint"));
			saveSettings();
		}
		else { m_state->setText(Text("idle")); m_message->setText(Text("serviceLost")); }
	}
}

void RECMainWindow::showAudioInfo(const QJsonObject &status)
{
	QStringList lines;
	for (const auto &key : QStringList{"mic", "system"})
	{
		const auto endpoint = status.value(key).toObject();
		if (endpoint.contains("error")) { lines << Text(key.toLatin1().constData()) + ": " + Text("deviceError") + " / " + endpoint.value("error").toString(); }
		else
		{
			lines << Text(key.toLatin1().constData()) + ": " + endpoint.value("name").toString();
			lines << Text(endpoint.value("muted").toBool() ? "muted" : "unmuted") + " / " + Text("volume")
				+ ": " + QString::number(endpoint.value("volume").toDouble() * 100, 'f', 0) + "%";
		}
	}
	lines << "" << Text("privacyHint");
	QMessageBox::information(this, Text("diagnostics"), lines.join('\n'));
	m_message->setText(Text("readyHint"));
}

void RECMainWindow::finishClose()
{
	if (m_active) { m_state->setText(Text("saving")); sendCommand({"--stop"}, true); }
	else { m_exitAfterStop = false; close(); }
}

void RECMainWindow::closeEvent(QCloseEvent *event)
{
	if (m_busy) { m_exitAfterStop = true; event->ignore(); return; }
	if (m_active)
	{
		QMessageBox prompt(QMessageBox::Question, Text("closeTitle"), Text("closeBody"), QMessageBox::NoButton, this);
		auto *yes = prompt.addButton(Text("closeYes"), QMessageBox::AcceptRole);
		prompt.addButton(Text("closeNo"), QMessageBox::RejectRole);
		prompt.exec();
		if (prompt.clickedButton() == yes) { m_exitAfterStop = true; finishClose(); }
		event->ignore();
		return;
	}
	m_countTimer.stop();
	saveSettings();
	m_tools->shutdown(); m_floating->hide();
	event->accept();
}
void RECMainWindow::updateTargetLabel()
{
	m_tools->setTarget(m_target->currentData().toString(), m_windowHandle, m_region);
	if (m_target->currentIndex() == 0) { m_targetLabel->setText(Text("primary")); }
	else if (m_target->currentIndex() == 1) { m_targetLabel->setText(m_windowHandle.isEmpty() ? Text("chooseWindow") : m_windowTitle); }
	else { m_targetLabel->setText(m_region.isEmpty() ? Text("chooseRegion") : QString("%1,%2 / %3 x %4 px").arg(m_region.x()).arg(m_region.y()).arg(m_region.width()).arg(m_region.height())); }
}
QStringList RECMainWindow::targetArguments() const
{
	QStringList options{"--overlay-state", m_tools->statePath()};
	if (m_target->currentIndex() == 1) { options << "--window-handle" << m_windowHandle; }
	if (m_target->currentIndex() == 2) { options << "--region" << QString("%1,%2,%3,%4").arg(m_region.x()).arg(m_region.y()).arg(m_region.width()).arg(m_region.height()); }
	return options;
}
void RECMainWindow::selectTarget()
{
	if (m_target->currentIndex() == 1) { sendCommand({"--list-windows"}, true); return; }
	if (m_target->currentIndex() != 2) { return; }
	auto *screen = windowHandle() ? windowHandle()->screen() : QGuiApplication::primaryScreen();
	hide();
	RECRegionSelector selector(screen, Text("regionHint"));
	if (!selector.isAvailable())
	{
		show();
		m_message->setText(Text("regionMappingError"));
		return;
	}
	if (selector.exec() == QDialog::Accepted) { m_region = selector.physicalRegion(); }
	show();
	raise();
	updateTargetLabel();
	m_message->setText(Text("readyHint"));
	updateControls();
}
void RECMainWindow::chooseWindow(const QJsonObject &status)
{
	QDialog dialog(this);
	dialog.setWindowTitle(Text("chooseWindow"));
	dialog.resize(640, 430);
	auto *layout = new QVBoxLayout(&dialog);
	layout->addWidget(new QLabel(Text("windowPolicy")));
	auto *list = new QListWidget;
	list->setObjectName("windowList");
	layout->addWidget(list);
	for (const auto &value : status.value("windows").toArray())
	{
		const auto window = value.toObject();
		auto *item = new QListWidgetItem(window.value("title").toString(), list);
		item->setData(Qt::UserRole, window.value("handle").toString());
	}
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
	auto *refresh = buttons->addButton(Text("refreshWindows"), QDialogButtonBox::ActionRole);
	layout->addWidget(buttons);
	connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	connect(refresh, &QPushButton::clicked, &dialog, [&dialog] { dialog.done(2); });
	connect(list, &QListWidget::itemDoubleClicked, &dialog, [&dialog] { dialog.accept(); });
	const int result = dialog.exec();
	if (result == 2) { sendCommand({"--list-windows"}, true); return; }
	if (result == QDialog::Accepted && list->currentItem())
	{
		m_windowHandle = list->currentItem()->data(Qt::UserRole).toString();
		m_windowTitle = list->currentItem()->text();
	}
	updateTargetLabel();
	m_message->setText(Text("readyHint"));
}

}
