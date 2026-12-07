#include "core/CallDay.h"
#include <QLocale>
#include "core/Sun.h"
#include <QTimeZone>

namespace {
constexpr qint64 kMin = 60000;
constexpr qint64 kStep = 15 * kMin;
constexpr qint64 kEdge = 240 * kMin;

qint64 floorDiv(qint64 a, qint64 b)
{
    qint64 q = a / b;
    return (a % b != 0 && a < 0) ? q - 1 : q;
}
QDateTime fromMs(qint64 ms) { return QDateTime::fromMSecsSinceEpoch(ms); }

// "now", "42 min", "1 h 15 m" (state-model.js countdown).
QString countdown(const QDateTime& from, const QDateTime& to)
{
    const qint64 mins = floorDiv(to.toMSecsSinceEpoch() - from.toMSecsSinceEpoch(), kMin);
    if (mins < 1) return QStringLiteral("now");
    if (mins < 60) return QString::number(mins) + QStringLiteral(" min");
    return QString::number(mins / 60) + QStringLiteral(" h ") + QString::number(mins % 60) + QStringLiteral(" m");
}

// Civil dawn and dusk whose local date is `day`, picked from the UTC dates before, of and after it.
// Where the sun never reaches civil twilight that day, fall back to local 06:00 and 18:00.
DayWindow forDay(QDate day, LatLon at)
{
    DayWindow w;
    for (int off = -1; off <= 1; ++off) {
        const SunEvents ev = sunEvents(day.addDays(off), at.lat, at.lon);
        if (ev.civilDawn && ev.civilDawn->toLocalTime().date() == day) w.dawn = *ev.civilDawn;
        if (ev.civilDusk && ev.civilDusk->toLocalTime().date() == day) w.dusk = *ev.civilDusk;
    }
    if (!w.dawn.isValid()) w.dawn = QDateTime(day, QTime(6, 0));
    if (!w.dusk.isValid()) w.dusk = QDateTime(day, QTime(18, 0));
    w.start = floor15(fromMs(w.dawn.toMSecsSinceEpoch() - kEdge));
    w.end = ceil15(fromMs(w.dusk.toMSecsSinceEpoch() + kEdge));
    return w;
}
} // namespace

QDateTime floor15(const QDateTime& t) { return fromMs(floorDiv(t.toMSecsSinceEpoch(), kStep) * kStep); }

QDateTime ceil15(const QDateTime& t) { return fromMs(-floorDiv(-t.toMSecsSinceEpoch(), kStep) * kStep); }

DayWindow dayWindow(const QDateTime& now, LatLon at)
{
    DayWindow w = forDay(now.toLocalTime().date(), at);
    if (now >= w.end) {
        // Calendar-day add, so a DST change does not shift the date.
        w = forDay(now.toLocalTime().date().addDays(1), at);
        w.tomorrow = true;
    } else if (now < w.start) {
        w.start = floor15(now);
    }
    return w;
}

int stepIndex(const QList<QDateTime>& times, const QDateTime& t)
{
    const qint64 ms = floor15(t).toMSecsSinceEpoch();
    for (int i = 0; i < times.size(); ++i)
        if (times[i].toMSecsSinceEpoch() == ms) return i;
    return -1;
}

QString clock12(const QDateTime& t)
{
    return QLocale::c().toString(t.toLocalTime(), QStringLiteral("h:mm AP"));
}

QString lookingAtCopy(const QDateTime& chosen, const QDateTime& now, const DayWindow& day)
{
    const qint64 diff = chosen.toMSecsSinceEpoch() - now.toMSecsSinceEpoch();
    if (qAbs(diff) < kMin) return QStringLiteral("Now \u00B7 ") + clock12(chosen);
    const QString when = diff > 0 ? QStringLiteral("in ") + countdown(now, chosen) : countdown(chosen, now) + QStringLiteral(" ago");
    const QString prefix = day.tomorrow ? QStringLiteral("Tomorrow ") : QString();
    return prefix + clock12(chosen) + QStringLiteral(" \u00B7 ") + when;
}
