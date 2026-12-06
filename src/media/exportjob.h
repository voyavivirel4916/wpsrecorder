// exportjob.h: Bounded asynchronous post-processing with protected outputs. Created 2026-12-03.
#ifndef REC_EXPORT_JOB_H
#define REC_EXPORT_JOB_H
#include <functional>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QVector>
#include <QTimer>
#include <QTemporaryDir>
namespace rec
{
class RECExportJob : public QObject
{
public:
	explicit RECExportJob(QObject *parent);
	virtual ~RECExportJob() override;
	void start(const QJsonObject &project, const QString &output);
	void cancel();
	bool isActive() const;
	std::function<void(double)> m_progress;
	std::function<void(bool, const QString &)> m_finished;
private:
	QTemporaryDir m_filterStorage;
	QProcess m_process;
	QTimer m_timeout;
	QJsonObject m_project;
	QJsonArray m_segments;
	QVector<bool> m_hasAudio;
	QString m_output;
	QString m_temporary;
	QByteArray m_stdout;
	QByteArray m_stderr;
	int m_probeIndex = 0;
	double m_duration = 0;
	bool m_active = false;
	bool m_encoding = false;
	bool m_verifying = false;
	bool m_cancelled = false;
	bool m_ownsTemporary = false;
	void probeNext();
	void encode();
	void processFinished(int exitCode, QProcess::ExitStatus status);
	void readOutput();
	void complete(bool success, const QString &message);
};
QJsonObject RunExport(const QString &projectPath, const QString &output);
}
#endif
