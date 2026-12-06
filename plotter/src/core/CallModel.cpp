#include "core/CallModel.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace {
constexpr int kBestHorizonSteps = 48; // 12 h at 15 min steps
constexpr double kDeadBandKt = 0.05;

struct Stop {
    double score;
    std::array<int, 3> rgb;
};
// wa-creel RAMP B.
constexpr Stop kRamp[] = {
    {0.0, {0x5b, 0x6b, 0x7b}}, {0.1, {0xf0, 0x8c, 0x3c}},  {0.25, {0xf0, 0xc3, 0x4c}},
    {0.5, {0xa8, 0xd9, 0x4c}}, {0.75, {0x35, 0xd0, 0x7f}}, {1.0, {0x5e, 0xff, 0xa8}},
};
constexpr int kRampN = sizeof(kRamp) / sizeof(kRamp[0]);

QString hm(const QDateTime& t) { return t.toLocalTime().toString(QStringLiteral("HH:mm")); }

QString depthText(int ft, DepthUnit u)
{
    double v = ft;
    if (u == DepthUnit::Metres) v = ft * 0.3048;
    else if (u == DepthUnit::Fathoms) v = ft / 6.0;
    return QString::number(static_cast<long long>(std::round(v)));
}
} // namespace

QColor scoreColor(double score)
{
    const double s = std::isfinite(score) ? std::min(1.0, std::max(0.0, score)) : 0.0;
    int k = 1;
    while (k < kRampN - 1 && s > kRamp[k].score) ++k;
    const Stop& a = kRamp[k - 1];
    const Stop& b = kRamp[k];
    const double f = (s - a.score) / (b.score - a.score);
    int c[3];
    for (int i = 0; i < 3; ++i)
        c[i] = static_cast<int>(std::round(a.rgb[i] + (b.rgb[i] - a.rgb[i]) * f));
    return QColor(c[0], c[1], c[2]);
}

QString callWord(const QString& state)
{
    if (state == QLatin1String("fish")) return QStringLiteral("Fish now");
    if (state == QLatin1String("fair")) return QStringLiteral("Fair");
    if (state == QLatin1String("marginal")) return QStringLiteral("Marginal");
    return QStringLiteral("Nothing yet");
}

QString strengthWord(double fed)
{
    if (fed >= 0.66) return QStringLiteral("strong");
    if (fed >= 0.33) return QStringLiteral("moderate");
    if (fed > 0.1) return QStringLiteral("light");
    return QStringLiteral("none");
}

AreaInfo areaAt(const CallSeries& s, int idx, const QList<QDateTime>& times)
{
    AreaInfo r;
    const auto& speed = s.speedKt;
    const int ns = static_cast<int>(speed.size());
    double delta = 0;
    if (idx + 1 < ns) delta = speed[idx + 1] - speed[idx];
    else if (idx > 0) delta = speed[idx] - speed[idx - 1];
    r.trend = delta < -kDeadBandKt ? QStringLiteral("easing")
              : delta > kDeadBandKt ? QStringLiteral("building")
                                    : QStringLiteral("steady");
    r.speedKt = idx >= 0 && idx < ns ? speed[idx] : 0;

    // An old-schema series has no score or fed arrays: the call reads as none.
    const bool hasScore = !s.score.isEmpty();
    const bool hasFed = !s.fed.isEmpty();
    const int nf = static_cast<int>(s.fed.size());
    if (hasFed && idx >= 0 && idx < nf) r.fed = s.fed[idx];

    if (hasFed) {
        r.pushing = idx > 0 && idx < nf && s.fed[idx] > s.fed[idx - 1];
        for (int i = std::min(idx, nf - 1); i >= 1; --i) {
            if (s.fed[i] > s.fed[i - 1]) {
                r.lastPush = times.value(i);
                break;
            }
        }
    }

    if (hasScore) {
        const int n = static_cast<int>(s.score.size());
        const auto stateAt = [&](int i) { return i >= 0 && i < s.state.size() ? s.state[i] : QString(); };
        r.state = stateAt(idx).isEmpty() ? QStringLiteral("none") : stateAt(idx);
        r.score = idx >= 0 && idx < n ? s.score[idx] : 0;
        const int last = std::min(idx + kBestHorizonSteps, n - 1);
        int peak = idx;
        for (int i = idx + 1; i <= last; ++i)
            if (s.score[i] > s.score[peak]) peak = i;
        const QString tier = stateAt(peak);
        if (!tier.isEmpty() && tier != QLatin1String("none")) {
            int runStart = peak;
            while (runStart > idx && stateAt(runStart - 1) == tier) --runStart;
            int runEnd = peak;
            while (runEnd < last && stateAt(runEnd + 1) == tier) ++runEnd;
            r.best = BestWindow{times.value(runStart), times.value(std::min(runEnd + 1, n - 1)),
                                times.value(peak), tier};
        }
    } else {
        r.state = QStringLiteral("none");
    }
    return r;
}

SheetLines sheetLines(const AreaInfo& info, const CallArea& area, const UnitPrefs& units)
{
    SheetLines l;
    l.verdict = callWord(info.state);

    const QString word = strengthWord(info.fed);
    QString cap = word;
    cap[0] = cap[0].toUpper();
    if (word == QLatin1String("none")) l.bait = QStringLiteral("No bait memory");
    else if (info.pushing) l.bait = cap + QStringLiteral(", pushing up now");
    else if (info.lastPush) l.bait = cap + QStringLiteral(", last push ") + hm(*info.lastPush);
    else l.bait = cap + QStringLiteral(", fading");

    const double k = units.speed == SpeedUnit::Knots ? 1.0
                     : units.speed == SpeedUnit::Mph ? 1852.0 / 1609.344
                                                     : 1.852;
    l.bottom = QString::number(std::round(info.speedKt * k * 10.0) / 10.0 + 0.0, 'f', 1) + QLatin1Char(' ') +
               unitLabel(Field::Sog, VesselState{}, units) + QStringLiteral(", ") + info.trend;

    if (!info.best) {
        l.best = QStringLiteral("No window in the next 12 h");
    } else {
        const BestWindow& b = *info.best;
        l.best = hm(b.start) + QStringLiteral(" to ") + hm(b.end) + QStringLiteral(", peak ") + hm(b.peakAt);
        if (b.tier != QLatin1String("fish")) l.best += QStringLiteral(", ") + callWord(b.tier).toLower();
    }

    l.depth = depthText(area.depthMinFt, units.depth) + QStringLiteral(" to ") +
              depthText(area.depthMaxFt, units.depth) + QLatin1Char(' ') +
              unitLabel(Field::Depth, VesselState{}, units) + QLatin1Char(' ') + area.side;
    return l;
}

QList<int> fishCounts(const QList<const CallSeries*>& series, int idxA, int idxB)
{
    QList<int> counts;
    for (int i = idxA; i <= idxB; ++i) {
        int n = 0;
        for (const CallSeries* s : series)
            if (s && i >= 0 && i < s->state.size() && s->state[i] == QLatin1String("fish")) ++n;
        counts.append(n);
    }
    return counts;
}
