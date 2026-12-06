// subtitles.cpp: UTF-8 SRT parsing, editing validation and timestamp lookup. Created 2026-12-03.
#include "subtitles.h"
#include <stdexcept>
#include <QRegularExpression>
namespace rec
{
namespace
{
qint64 Time(const QString &value)
{
	const auto match = QRegularExpression("^([0-9]{2,3}):([0-9]{2}):([0-9]{2})[,\\.]([0-9]{3})$").match(value);
	if (!match.hasMatch() || match.captured(2).toInt() > 59 || match.captured(3).toInt() > 59) { throw std::runtime_error("Invalid subtitle timestamp"); }
	return ((match.captured(1).toLongLong() * 60 + match.captured(2).toLongLong()) * 60 + match.captured(3).toLongLong()) * 1000 + match.captured(4).toLongLong();
}
QString TimeText(qint64 value)
{
	return QString("%1:%2:%3,%4").arg(value / 3600000, 2, 10, QChar('0')).arg(value / 60000 % 60, 2, 10, QChar('0'))
		.arg(value / 1000 % 60, 2, 10, QChar('0')).arg(value % 1000, 3, 10, QChar('0'));
}
}
QVector<RECSubtitle> ParseSrt(const QString &text)
{
	if (text.size() > 4 * 1024 * 1024) { throw std::runtime_error("Subtitle file is too large"); }
	auto normalized = text; normalized.remove(QChar(0xfeff)); normalized.replace("\r\n", "\n");
	QVector<RECSubtitle> result;
	for (const auto &block : normalized.trimmed().split(QRegularExpression("\n[ \t]*\n"), Qt::SkipEmptyParts))
	{
		auto lines = block.split('\n'); if (lines.size() < 3 || result.size() >= 10000) { throw std::runtime_error("Invalid subtitle block"); }
		const auto interval = lines[1].split(" --> ");
		if (interval.size() != 2) { throw std::runtime_error("Invalid subtitle interval"); }
		RECSubtitle subtitle{Time(interval[0].trimmed()), Time(interval[1].trimmed()), lines.mid(2).join('\n').trimmed()};
		if (subtitle.m_start < 0 || subtitle.m_end <= subtitle.m_start || subtitle.m_text.isEmpty() || subtitle.m_text.size() > 4000
			|| (!result.isEmpty() && subtitle.m_start < result.last().m_start)) { throw std::runtime_error("Invalid subtitle ordering or content"); }
		result.append(subtitle);
	}
	return result;
}
QString WriteSrt(const QVector<RECSubtitle> &subtitles)
{
	QString result;
	for (int index = 0; index < subtitles.size(); ++index)
	{
		const auto &subtitle = subtitles[index];
		result += QString::number(index + 1) + '\n' + TimeText(subtitle.m_start) + " --> " + TimeText(subtitle.m_end) + '\n' + subtitle.m_text + "\n\n";
	}
	ParseSrt(result); return result;
}
QString SubtitleAt(const QVector<RECSubtitle> &subtitles, qint64 milliseconds)
{
	QStringList active;
	for (const auto &subtitle : subtitles) { if (subtitle.m_start <= milliseconds && milliseconds < subtitle.m_end) { active.append(subtitle.m_text); } }
	return active.join('\n');
}
}
