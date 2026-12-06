// subtitles.h: Validated subtitle intervals shared by preview and export. Created 2026-12-03.
#ifndef REC_SUBTITLES_H
#define REC_SUBTITLES_H
#include <QString>
#include <QVector>
namespace rec
{
struct RECSubtitle { qint64 m_start = 0; qint64 m_end = 0; QString m_text; };
QVector<RECSubtitle> ParseSrt(const QString &text);
QString WriteSrt(const QVector<RECSubtitle> &subtitles);
QString SubtitleAt(const QVector<RECSubtitle> &subtitles, qint64 milliseconds);
}
#endif
