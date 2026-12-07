#pragma once
#include "core/Geo.h"
#include <QDateTime>
#include <QList>
#include <QString>

// Port of wa-creel day-window.js. "Local" is the system local time zone.
QDateTime floor15(const QDateTime& t);
QDateTime ceil15(const QDateTime& t);

struct DayWindow {
    QDateTime start, end, dawn, dusk;
    bool tomorrow = false;
};

// Local calendar day of `now` at `at`: start = floor15(civil dawn - 240 min), end = ceil15(civil dusk + 240 min).
// Once now >= end, the window is tomorrow's and tomorrow = true. Before start, start stretches left to floor15(now).
DayWindow dayWindow(const QDateTime& now, LatLon at);

// Index of t (floored to 15 min) in times, -1 when it is not on the axis.
int stepIndex(const QList<QDateTime>& times, const QDateTime& t);

// Local clock time on the 12-hour clock, always English AM/PM: "2:20 PM".
QString clock12(const QDateTime& t);

// "Now \u00B7 h:mm AP" within a minute of now, else "[Tomorrow ]h:mm AP \u00B7 in 2 h 34 m" or "... 1 h 25 m ago" (local 12-hour).
QString lookingAtCopy(const QDateTime& chosen, const QDateTime& now, const DayWindow& day);
