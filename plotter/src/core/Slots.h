#pragma once
#include "Fields.h"
#include <QJsonArray>
#include <QList>
#include <QStringView>
#include <QVariantList>
#include <functional>
#include <optional>

class FishingCall;
class QObject;
class Settings;
class VesselModel;

// Overlay slots on the chart page: four corners floating over the chart, and four bars (Top,
// Bottom, Left, Right) that shrink the chart viewport when on.
enum class SlotId { TL, TR, BL, BR, Top, Bottom, Left, Right };
enum class SlotSize { Small, Medium, Large }; // digit heights 8, 14 and 25 mm

struct SlotConfig {
    SlotId id;
    bool on;
    Field field;
    SlotSize size;
    bool operator==(const SlotConfig&) const = default;
};

// The eight slots in SlotId order: TL depth large on, TR sog large on, BL cog medium off,
// BR wtemp medium off, Top time small off, Bottom pos small off, Left stw medium off,
// Right hdg medium off.
QList<SlotConfig> defaultSlots();
// Always the eight slots in SlotId order. A slot with no entry takes its default; within an entry a
// missing or unknown value (on, field, size) takes that slot's default. Unknown ids are ignored;
// for a repeated id the first entry wins.
QList<SlotConfig> slotsFromJson(const QJsonArray& json);

// Stable JSON names: TL TR BL BR Top Bottom Left Right; small medium large.
QString slotIdName(SlotId id);
std::optional<SlotId> slotIdFromName(QStringView name);
std::optional<SlotSize> slotSizeFromName(QStringView name);
// Short UI label of a field: "Depth", "SOG", "STW", "COG", "HDG", "Water temp", "Position", "Time", "RPM", "Area", "Call", "Bottom speed".
QString fieldLabel(Field field);
// The widest text formatValue can produce for the field, one string per line (Position has two
// lines), for sizing a cell before any value is known.
QString widestSample(Field field);
// Every field in enum order as {name, label} maps, for the QML pickers. With chartView false the
// Area, Call and Bottom speed fields are left out (they belong to chart views).
QVariantList fieldChoices(bool chartView = true);
// Area, Call and Bottom speed: read from the fishing call, offered on chart views only.
bool isCallField(Field f);

// Shared by DraftSlotsModel and DraftCellsModel. The `formatted` (Value) or `unit` (Unit) role of a field.
enum class FieldText { Value, Unit };
// Area, Call and Bottom speed come from `call`; without one they read "--".
QString fieldRoleText(Field field, FieldText text, const VesselModel& vessel, const Settings& settings,
                      const FishingCall* call = nullptr);
// Calls `refresh` while `context` lives, whenever a unit setting changes those role texts.
void onUnitSettingsChanged(Settings& settings, QObject* context, const std::function<void()>& refresh);
