#include "core/FishingCall.h"
#include "core/CallModel.h"
#include "core/CallStore.h"
#include "core/Settings.h"
#include "core/VesselModel.h"
#include <QJsonArray>
#include <QLocale>
#include <QtDebug>
#include <algorithm>
#include <cmath>

namespace {
constexpr qint64 kStaleAfterS = 7 * 3600; // wa-creel STALE_AFTER_S
constexpr qint64 kStepS = 15 * 60;
constexpr double kNearestNm = 2.0;
constexpr double kMetersPerNm = 1852.0;
const QString kGray = QStringLiteral("#9aa3ab");
const LatLon kSeattle{47.6, -122.3};

QString nmText(double meters) { return QString::number(meters / kMetersPerNm, 'f', 1) + QStringLiteral(" nm"); }

// wa-creel pointInRing: even-odd ray cast with x = lon, y = lat.
bool pointInRing(LatLon p, const QList<LatLon>& ring)
{
    bool inside = false;
    for (qsizetype i = 0, j = ring.size() - 1; i < ring.size(); j = i++) {
        const double xi = ring[i].lon, yi = ring[i].lat, xj = ring[j].lon, yj = ring[j].lat;
        if ((yi > p.lat) != (yj > p.lat) && p.lon < (xj - xi) * (p.lat - yi) / (yj - yi) + xi) inside = !inside;
    }
    return inside;
}

// The Area slot's name for an area: its side ("east flank"), else its name.
QString label(const CallArea& a) { return a.side.isEmpty() ? a.name : a.side; }
} // namespace

std::optional<GeoBox> viewBox(double w, double h, const std::function<LatLon(QPointF)>& toCoordinate)
{
    if (w < 1 || h < 1) return std::nullopt;
    GeoBox b{90, 180, -90, -180};
    for (const QPointF px : {QPointF(0, 0), QPointF(w, 0), QPointF(0, h), QPointF(w, h)}) {
        const LatLon c = toCoordinate(px);
        b.south = std::min(b.south, c.lat);
        b.north = std::max(b.north, c.lat);
        b.west = std::min(b.west, c.lon);
        b.east = std::max(b.east, c.lon);
    }
    return b;
}

FishingCall::FishingCall(CallStore& store, VesselModel& vessel, Settings& settings, std::function<QDateTime()> now,
                         QObject* parent)
    : QObject(parent), m_store(store), m_vessel(vessel), m_settings(settings), m_now(std::move(now))
{
    connect(&m_vessel, &VesselModel::changed, this, &FishingCall::onVessel);
    connect(&m_settings, &Settings::speedUnitChanged, this, &FishingCall::timeChanged);
    connect(&m_settings, &Settings::depthUnitChanged, this, &FishingCall::timeChanged);
    m_tick.setInterval(60 * 1000);
    connect(&m_tick, &QTimer::timeout, this, &FishingCall::timeChanged);
    m_tick.start();
    // Whatever moved the fields (tick, chosen time, units) is the base for onVessel's next compare.
    connect(this, &FishingCall::timeChanged, this, [this] { m_fieldsKey = fieldsKey(); });
    reload();
}

void FishingCall::setCheckOffline(bool offline)
{
    if (m_checkOffline == offline) return;
    m_checkOffline = offline;
    emit timeChanged();
}

void FishingCall::reload()
{
    m_areas.clear();
    m_state.reset();
    if (const auto body = m_store.areas())
        if (auto areas = parseCallAreas(*body)) m_areas = std::move(*areas);
    m_boxes.clear();
    m_containsAt.reset();
    for (const CallArea& a : m_areas) { // parseCallAreas gives every ring at least four points
        Box b{a.ring[0].lat, a.ring[0].lon, a.ring[0].lat, a.ring[0].lon};
        for (const LatLon& p : a.ring) {
            b.south = std::min(b.south, p.lat);
            b.north = std::max(b.north, p.lat);
            b.west = std::min(b.west, p.lon);
            b.east = std::max(b.east, p.lon);
        }
        m_boxes.append(b);
    }
    m_inView = inViewIds();
    if (auto state = m_store.parsedState()) { // the store's parse: a new call is parsed once
        m_state = std::move(*state);
        // Ids with no outline are skipped, never drawn from a guess (spec 6.3).
        int unknown = 0;
        for (auto it = m_state->series.begin(); it != m_state->series.end();) {
            if (area(it.key())) {
                ++it;
            } else {
                it = m_state->series.erase(it);
                ++unknown;
            }
        }
        if (unknown > 0)
            qInfo().noquote() << QStringLiteral("Fishing call: %1 area id(s) in the call have no outline, skipped")
                                     .arg(unknown);
    }
    emit changed();
    emit timeChanged();
}

void FishingCall::setVisibleBounds(double south, double west, double north, double east)
{
    m_view = Box{south, west, north, east};
    auto ids = inViewIds();
    if (ids == m_inView) return;
    m_inView = std::move(ids);
    emit timeChanged();
}

std::optional<QSet<QString>> FishingCall::inViewIds() const
{
    if (!m_view) return std::nullopt;
    QSet<QString> out;
    for (qsizetype i = 0; i < m_areas.size(); ++i) {
        const Box& b = m_boxes[i];
        if (b.south <= m_view->north && b.north >= m_view->south && b.west <= m_view->east && b.east >= m_view->west)
            out.insert(m_areas[i].id);
    }
    return out;
}

int FishingCall::step() const { return m_state ? stepIndex(m_state->times, chosen()) : -1; }

QDateTime FishingCall::chosen() const { return m_chosen.isValid() ? m_chosen : m_now(); }

void FishingCall::setBarOpen(bool open)
{
    if (open == m_barOpen) return;
    m_barOpen = open;
    if (!open) m_chosen = QDateTime();
    emit timeChanged();
}

void FishingCall::choose(qint64 msSinceEpoch)
{
    setChosen(clampToDay(floor15(QDateTime::fromMSecsSinceEpoch(msSinceEpoch).addSecs(kStepS / 2))));
}

void FishingCall::stepBy(int steps) { setChosen(clampToDay(floor15(chosen()).addSecs(qint64(steps) * kStepS))); }

void FishingCall::backToNow()
{
    m_chosen = QDateTime();
    emit timeChanged();
}

void FishingCall::setChosen(const QDateTime& t)
{
    m_chosen = t;
    emit timeChanged();
}

std::optional<LatLon> FishingCall::ownShip() const
{
    const VesselState& s = m_vessel.state();
    if (!s.lat || !s.lon) return std::nullopt;
    return LatLon{*s.lat, *s.lon};
}

DayWindow FishingCall::window() const
{
    LatLon at = kSeattle;
    if (const auto p = ownShip()) {
        at = *p;
    } else if (!m_areas.isEmpty()) {
        double lat = 0, lon = 0;
        for (const CallArea& a : m_areas) {
            lat += a.centroid.lat;
            lon += a.centroid.lon;
        }
        at = {lat / m_areas.size(), lon / m_areas.size()};
    }
    return dayWindow(m_now(), at);
}

QList<QDateTime> FishingCall::daySteps(const DayWindow& w) const
{
    QList<QDateTime> out;
    for (QDateTime t = w.start; t <= w.end; t = t.addSecs(kStepS)) out.append(t);
    return out;
}

QDateTime FishingCall::clampToDay(const QDateTime& t) const
{
    const DayWindow w = window();
    return t < w.start ? w.start : t > w.end ? w.end : t;
}

QVariantMap FishingCall::day() const
{
    const QDateTime now = m_now();
    const DayWindow w = window();
    const QList<QDateTime> steps = daySteps(w);

    QList<int> counts;
    if (m_state) {
        QList<const CallSeries*> inView;
        for (auto it = m_state->series.cbegin(); it != m_state->series.cend(); ++it)
            if (!m_inView || m_inView->contains(it.key())) inView.append(&it.value());
        counts = fishCounts(inView, 0, int(m_state->times.size()) - 1);
    }
    const QDateTime nowStep = floor15(now);
    int nowIndex = -1;
    QVariantList list;
    for (int i = 0; i < steps.size(); ++i) {
        const QDateTime& t = steps[i];
        if (t == nowStep) nowIndex = i;
        const int k = m_state ? stepIndex(m_state->times, t) : -1;
        list.append(QVariantMap{{QStringLiteral("t"), t.toMSecsSinceEpoch()},
                                {QStringLiteral("label"), clock12(t)},
                                {QStringLiteral("count"), k >= 0 ? counts.value(k) : 0},
                                {QStringLiteral("inCall"), k >= 0}});
    }
    return QVariantMap{{QStringLiteral("start"), w.start.toMSecsSinceEpoch()},
                       {QStringLiteral("end"), w.end.toMSecsSinceEpoch()},
                       {QStringLiteral("dawn"), w.dawn.toMSecsSinceEpoch()},
                       {QStringLiteral("dusk"), w.dusk.toMSecsSinceEpoch()},
                       {QStringLiteral("tomorrow"), w.tomorrow},
                       {QStringLiteral("nowIndex"), nowIndex},
                       {QStringLiteral("steps"), list},
                       {QStringLiteral("lookingAt"), lookingAtCopy(chosen(), now, w)}};
}

QString FishingCall::chip() const
{
    if (!m_state)
        return m_checkOffline ? QStringLiteral("No fishing call yet: connect to a network")
                              : QStringLiteral("No fishing call yet: download failed");
    if (step() < 0) return QStringLiteral("No call for this time");
    // A time's day when it is not today: "yesterday", "tomorrow", else the short weekday ("Wed").
    const QDate today = m_now().toLocalTime().date();
    const auto dayTime = [&today](const QDateTime& t) {
        const QDateTime local = t.toLocalTime();
        const qint64 days = today.daysTo(local.date());
        const QString day = days == 0 ? QString()
                          : days == -1 ? QStringLiteral("yesterday ")
                          : days == 1 ? QStringLiteral("tomorrow ")
                                      : QLocale::c().toString(local, QStringLiteral("ddd "));
        return day + clock12(local);
    };
    const QString from = QStringLiteral("Call from ") + dayTime(m_state->generatedAt);
    if (chipAlert()) return from + QStringLiteral(" is old");
    return from + QStringLiteral(", good to ") + dayTime(m_state->times.last());
}

bool FishingCall::chipAlert() const
{
    if (!m_state || step() < 0) return true;
    return m_state->stale || m_state->generatedAt.secsTo(m_now()) > kStaleAfterS;
}

const CallArea* FishingCall::area(const QString& id) const
{
    for (const CallArea& a : m_areas)
        if (a.id == id) return &a;
    return nullptr;
}

// The first area whose ring holds p; a point outside an area's box skips its ring.
const CallArea* FishingCall::containing(LatLon p) const
{
    if (m_containsAt && m_containsAt->lat == p.lat && m_containsAt->lon == p.lon) return m_contains;
    m_contains = nullptr;
    for (qsizetype i = 0; i < m_areas.size(); ++i) {
        const Box& b = m_boxes[i];
        if (p.lat < b.south || p.lat > b.north || p.lon < b.west || p.lon > b.east) continue;
        if (pointInRing(p, m_areas[i].ring)) {
            m_contains = &m_areas[i];
            break;
        }
    }
    m_containsAt = p;
    return m_contains;
}

// wa-creel nearestArea: by centroid distance. *meters is set when an area is returned.
const CallArea* FishingCall::nearest(LatLon p, double* meters) const
{
    const CallArea* best = nullptr;
    for (const CallArea& a : m_areas) {
        const double d = distanceM(p, a.centroid);
        if (!best || d < *meters) {
            best = &a;
            *meters = d;
        }
    }
    return best;
}

const CallSeries* FishingCall::series(const QString& id) const
{
    if (!m_state) return nullptr;
    const auto it = m_state->series.constFind(id);
    return it == m_state->series.cend() ? nullptr : &it.value();
}

QString FishingCall::areaAt(double lat, double lon) const
{
    const CallArea* a = containing({lat, lon});
    return a ? a->id : QString();
}

QString FishingCall::areaForSheet() const
{
    const auto p = ownShip();
    if (!p) return QString();
    if (const CallArea* a = containing(*p)) return a->id;
    double m = 0;
    const CallArea* n = nearest(*p, &m);
    return n && m <= kNearestNm * kMetersPerNm ? n->id : QString();
}

QVariantMap FishingCall::sheet(const QString& areaId) const
{
    const CallArea* a = area(areaId);
    if (!a) return {};
    const UnitPrefs units = m_settings.unitPrefs();
    const CallSeries* s = series(areaId);
    const int k = step();

    QVariantMap m;
    const qsizetype comma = a->name.lastIndexOf(QLatin1Char(','));
    m[QStringLiteral("title")] = comma < 0 ? a->name : a->name.left(comma).trimmed();
    m[QStringLiteral("subtitle")] = comma < 0 ? QString() : a->name.mid(comma + 1).trimmed();
    if (s && k >= 0) {
        const AreaInfo info = ::areaAt(*s, k, m_state->times);
        const SheetLines lines = sheetLines(info, *a, units);
        m[QStringLiteral("word")] = lines.verdict;
        m[QStringLiteral("color")] = scoreColor(info.score).name();
        m[QStringLiteral("bottom")] = lines.bottom;
        m[QStringLiteral("bait")] = lines.bait;
        m[QStringLiteral("depth")] = lines.depth;
        m[QStringLiteral("best")] = lines.best;
    } else {
        m[QStringLiteral("word")] = QStringLiteral("No call");
        m[QStringLiteral("color")] = kGray;
        m[QStringLiteral("bottom")] = QString();
        m[QStringLiteral("bait")] = QString();
        m[QStringLiteral("depth")] = sheetLines(AreaInfo{}, *a, units).depth;
        m[QStringLiteral("best")] = QString();
    }

    QString distance;
    if (const auto p = ownShip())
        distance = pointInRing(*p, a->ring) ? QStringLiteral("You are here") : nmText(distanceM(*p, a->centroid));
    m[QStringLiteral("distance")] = distance;

    const QList<QDateTime> steps = daySteps(window());
    const QDateTime at = floor15(chosen());
    QVariantList strip;
    int stripIndex = -1;
    for (int i = 0; i < steps.size(); ++i) {
        if (steps[i] == at) stripIndex = i;
        const int j = s ? stepIndex(m_state->times, steps[i]) : -1;
        strip.append(j >= 0 ? scoreColor(s->score[j]).name() : kGray);
    }
    m[QStringLiteral("strip")] = strip;
    m[QStringLiteral("stripIndex")] = stripIndex;
    return m;
}

QJsonObject FishingCall::modelStamp(double lat, double lon, const QDateTime& now) const
{
    if (!m_state) return {};
    const CallArea* a = containing({lat, lon});
    const CallSeries* s = a ? series(a->id) : nullptr;
    if (!s) return {};
    const int k = stepIndex(m_state->times, now);
    if (k < 0 || k >= s->score.size() || k >= s->state.size()) return {};
    return QJsonObject{{QStringLiteral("areaId"), a->id},
                       {QStringLiteral("score"), s->score[k]},
                       {QStringLiteral("state"), s->state[k]},
                       {QStringLiteral("modelTime"), m_state->times[k].toString(Qt::ISODate)}};
}

QString FishingCall::areaName(const QString& id) const
{
    const CallArea* a = area(id);
    return a ? a->name : QString();
}

QJsonObject FishingCall::areasGeoJson() const
{
    QJsonArray features;
    for (const CallArea& a : m_areas) {
        QJsonArray ring;
        for (const LatLon& p : a.ring) ring.append(QJsonArray{p.lon, p.lat});
        QJsonArray scores;
        if (m_state) {
            const CallSeries* s = series(a.id);
            for (qsizetype i = 0; i < m_state->times.size(); ++i) scores.append(s ? s->score[i] : -1.0);
        }
        features.append(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("Feature")},
            {QStringLiteral("geometry"), QJsonObject{{QStringLiteral("type"), QStringLiteral("Polygon")},
                                                     {QStringLiteral("coordinates"), QJsonArray{ring}}}},
            {QStringLiteral("properties"), QJsonObject{{QStringLiteral("id"), a.id}, {QStringLiteral("s"), scores}}}});
    }
    return QJsonObject{{QStringLiteral("type"), QStringLiteral("FeatureCollection")},
                       {QStringLiteral("features"), features}};
}

// Fields follow the chosen time only while the bar is open (spec 6.6).
int FishingCall::fieldStep() const
{
    if (!m_state) return -1;
    return stepIndex(m_state->times, m_barOpen ? chosen() : m_now());
}

QString FishingCall::fieldValue(Field f) const
{
    const auto p = ownShip();
    const CallArea* a = p ? containing(*p) : nullptr;
    const CallSeries* s = a ? series(a->id) : nullptr;
    const int k = s ? fieldStep() : -1;
    switch (f) {
    case Field::Area:
        if (!p) return QStringLiteral("No position");
        return a ? label(*a) : QStringLiteral("Open water");
    case Field::Call:
        if (k < 0) return QStringLiteral("No call");
        return callWord(s->state[k]) + QStringLiteral(", ") + QString::number(std::lround(s->score[k] * 100));
    case Field::BottomSpeed: {
        if (k < 0) return QStringLiteral("--");
        return QString::number(std::round(fromKnots(s->speedKt[k], m_settings.unitPrefs().speed) * 10.0) / 10.0 + 0.0, 'f', 1);
    }
    default:
        return QString();
    }
}

QString FishingCall::fieldUnit(Field f) const
{
    switch (f) {
    case Field::Area: {
        const auto p = ownShip();
        if (!p || containing(*p)) return QString();
        double m = 0;
        const CallArea* n = nearest(*p, &m);
        if (!n || m > kNearestNm * kMetersPerNm) return QString();
        return QStringLiteral("Nearest: ") + label(*n) + QStringLiteral(", ") + nmText(m);
    }
    case Field::BottomSpeed:
        return unitLabel(Field::Sog, VesselState{}, m_settings.unitPrefs());
    default:
        return QString();
    }
}

QString FishingCall::fieldsKey() const
{
    QString key;
    for (Field f : {Field::Area, Field::Call, Field::BottomSpeed}) key += fieldValue(f) + u'|' + fieldUnit(f) + u'|';
    return key;
}

// Position updates arrive many times a second; signal only when a call field changes.
void FishingCall::onVessel()
{
    if (fieldsKey() == m_fieldsKey) return;
    emit timeChanged(); // sets m_fieldsKey
}
