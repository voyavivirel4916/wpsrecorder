// inferencejob.h: Owned offline speech tools, atomic outputs and cancellation. Created 2026-12-03.
#ifndef REC_INFERENCE_JOB_H
#define REC_INFERENCE_JOB_H
#include <functional>
#include <QObject>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
namespace rec
{
class RECInferenceJob : public QObject
{
public:
	explicit RECInferenceJob(QObject *parent);
	virtual ~RECInferenceJob() override;
	void start(const QString &kind, const QJsonObject &options, const QString &output);
	void cancel();
	bool isActive() const;
	std::function<void(double)> m_progress;
	std::function<void(bool, const QString &)> m_finished;
private:
	QTemporaryDir m_storage;
	QProcess m_process;
	QTimer m_timeout;
	QString m_kind;
	QJsonObject m_options;
	QString m_output;
	QString m_temporary;
	QByteArray m_log;
	int m_stage = 0;
	bool m_active = false;
	bool m_cancelled = false;
	bool m_ownsTemporary = false;
	void next();
	void complete(bool success, const QString &message);
};
QJsonObject RunInference(const QString &kind, const QString &project, const QString &output);
}
#endif
