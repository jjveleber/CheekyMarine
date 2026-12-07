#pragma once
#include "core/CallData.h"
#include "core/Fields.h"
#include <QColor>
#include <QDateTime>
#include <QList>
#include <QString>
#include <optional>

// Port of wa-creel static/js/on-water/state-model.js (sheet and color helpers).

QColor scoreColor(double score);          // wa-creel RAMP, clamped to [0,1]; NaN reads as 0
QString callWord(const QString& state);   // "Fish now", "Fair", "Marginal", else "Nothing yet"
QString strengthWord(double fed);         // strong >= 0.66, moderate >= 0.33, light > 0.1, else none
double fromKnots(double kt, SpeedUnit u); // a call speed (knots) in the speed unit

struct BestWindow {
    QDateTime start, end, peakAt;
    QString tier;
};

struct AreaInfo {
    double speedKt = 0;
    QString trend; // easing, building, steady (0.05 kt dead band)
    double fed = 0;
    bool pushing = false;
    std::optional<QDateTime> lastPush;
    QString state;
    double score = 0;
    std::optional<BestWindow> best; // over BEST_HORIZON_STEPS = 48
};

AreaInfo areaAt(const CallSeries& s, int idx, const QList<QDateTime>& times);

struct SheetLines {
    QString verdict, bottom, bait, best, depth;
};

SheetLines sheetLines(const AreaInfo& info, const CallArea& area, const UnitPrefs& units);

// Count of series with state "fish" at each step idxA..idxB inclusive; steps off an axis count zero.
QList<int> fishCounts(const QList<const CallSeries*>& series, int idxA, int idxB);
