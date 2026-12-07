#include "core/Views.h"
#include <QJsonDocument>
#include <QtTest>

namespace {
QJsonObject parse(const char* json) { return QJsonDocument::fromJson(json).object(); }
QJsonArray parseArray(const char* json) { return QJsonDocument::fromJson(json).array(); }
const QString kTwoCols = QStringLiteral("2x2:0,0,1,2;1,0,1,2");
} // namespace

class TstViews : public QObject {
    Q_OBJECT
private slots:
    void whitespaceOnlyNameIsFloored() {
        QCOMPARE(viewFromJson(QJsonObject{{"name", "   "}}).name, QStringLiteral("View"));
        QCOMPARE(viewFromJson(QJsonObject{{"name", " a "}}).name, QStringLiteral(" a "));
    }

    void chartNames() {
        for (ViewChart c : {ViewChart::Nav, ViewChart::Fish, ViewChart::None})
            QCOMPARE(viewChartFromName(viewChartName(c)), std::optional<ViewChart>(c));
        QCOMPARE(viewChartName(ViewChart::Nav), QStringLiteral("nav"));
        QCOMPARE(viewChartName(ViewChart::Fish), QStringLiteral("fish"));
        QCOMPARE(viewChartName(ViewChart::None), QStringLiteral("none"));
        QVERIFY(!viewChartFromName(u"warp").has_value());
    }

    void shippedViews() {
        const QList<View> v = ::shippedViews(1000);
        QCOMPARE(v.size(), 3);
        QCOMPARE(v[0].id, QStringLiteral("shipped-nav"));
        QCOMPARE(v[1].id, QStringLiteral("shipped-fish"));
        QCOMPARE(v[2].id, QStringLiteral("shipped-big"));
        for (const View& x : v) {
            QVERIFY(x.favorite);
            QCOMPARE(x.created, qint64(1000));
            QCOMPARE(x.modified, qint64(1000));
            QCOMPARE(x.slotList, defaultViewSlots());
            QCOMPARE(x.cells.layout, kTwoCols);
            QCOMPARE(x.cells.fields, (QList<Field>{Field::Depth, Field::Sog}));
        }
        QCOMPARE(v[0].name, QStringLiteral("Navigation"));
        QCOMPARE(v[0].chart, ViewChart::Nav);
        QCOMPARE(v[0].shortName, QStringLiteral("Nav"));
        QCOMPARE(v[1].shortName, QStringLiteral("Fish"));
        QCOMPARE(v[0].icon, QStringLiteral("compass"));
        QCOMPARE(v[0].slotList[0], (ViewSlot{SlotId::TL, true, Field::Depth, 25}));
        QCOMPARE(v[0].slotList[1], (ViewSlot{SlotId::TR, true, Field::Sog, 25}));
        for (int i = 2; i < 8; ++i) QVERIFY(!v[0].slotList[i].on);
        QCOMPARE(v[1].name, QStringLiteral("Fishing"));
        QCOMPARE(v[1].chart, ViewChart::Fish);
        QCOMPARE(v[1].icon, QStringLiteral("fish"));
        QCOMPARE(v[2].name, QStringLiteral("Big numbers"));
        QCOMPARE(v[2].shortName, QStringLiteral("Big #"));
        QCOMPARE(v[2].icon, QStringLiteral("hash"));
        QCOMPARE(v[2].chart, ViewChart::None);
    }

    void callRoundTrip() {
        View v = ::shippedViews(5)[0];
        v.call = ViewCall{true, "hide", "strong", "red", "top", "always", "off", "stale"};
        v.call.catches = "hide";
        const View back = viewFromJson(viewToJson(v));
        QCOMPARE(back.call, v.call);
        QCOMPARE(back, v);
    }

    void callDefaults() {
        const View fish = viewFromJson(parse(R"({"id":"shipped-fish"})"));
        QVERIFY(fish.call.on);
        QCOMPARE(fish.call.areas, QStringLiteral("show"));
        QCOMPARE(fish.call.fill, QStringLiteral("medium"));
        QCOMPARE(fish.call.night, QStringLiteral("dim"));
        QCOMPARE(fish.call.bar, QStringLiteral("bottom"));
        QCOMPARE(fish.call.barMode, QStringLiteral("tap"));
        QCOMPARE(fish.call.barCounts, QStringLiteral("on"));
        QCOMPARE(fish.call.chip, QStringLiteral("always"));
        QCOMPARE(fish.call.catches, QStringLiteral("show"));
        QVERIFY(!viewFromJson(parse(R"({"id":"shipped-nav"})")).call.on);
        QVERIFY(!viewFromJson(parse(R"({"id":"mine"})")).call.on);
        QVERIFY(::shippedViews(5)[1].call.on);
        QVERIFY(!::shippedViews(5)[0].call.on);
        QVERIFY(viewToJson(::shippedViews(5)[1]).value("call").toObject().value("on").toBool());
    }

    void callBadValues() {
        const View v = viewFromJson(parse(R"({"id":"a","call":{"on":true,"fill":"huge","bar":"left","catches":"maybe","tint":"x"}})"));
        QVERIFY(v.call.on);
        QCOMPARE(v.call.fill, QStringLiteral("medium"));
        QCOMPARE(v.call.bar, QStringLiteral("bottom"));
        QCOMPARE(v.call.catches, QStringLiteral("show"));
        const QJsonObject back = viewToJson(v).value("call").toObject();
        QCOMPARE(back.value("tint").toString(), QStringLiteral("x"));
        QCOMPARE(back.value("fill").toString(), QStringLiteral("medium"));
        QCOMPARE(viewFromJson(viewToJson(v)), v);
    }

    void jsonRoundTrip() {
        for (const View& v : ::shippedViews(1234567890123LL)) QCOMPARE(viewFromJson(viewToJson(v)), v);
    }

    void unknownKeysSurvive() {
        const QJsonObject o = parse(R"({"id":"a","name":"X","colour":"red","slots":[{"id":"TL","on":true,"glow":true}]})");
        const QJsonObject back = viewToJson(viewFromJson(o));
        QCOMPARE(back.value("colour").toString(), QStringLiteral("red"));
        const QJsonObject tl = back.value("slots").toArray().at(int(SlotId::TL)).toObject();
        QCOMPARE(tl.value("glow"), QJsonValue(true));
        QCOMPARE(tl.value("on"), QJsonValue(true));
        QVERIFY(!back.value("slots").toArray().at(int(SlotId::TR)).toObject().contains("glow"));
        QCOMPARE(viewFromJson(back), viewFromJson(o));
    }

    void badFieldsTakeDefaults() {
        const QJsonObject o = parse(R"({"id":"a","name":"X","chart":"3d","icon":"dragon",
            "cells":{"layout":"2x3:0,0,2,1","fields":["warp","sog","x"]},
            "slots":[{"id":"BL","sizeMm":2},{"id":"BR","size":"large"},{"id":"Top","sizeMm":33.27}]})");
        const View v = viewFromJson(o);
        QCOMPARE(v.chart, ViewChart::Nav);
        QCOMPARE(v.icon, QStringLiteral("anchor"));
        QCOMPARE(v.cells.layout, kTwoCols);
        QCOMPARE(v.cells.fields, (QList<Field>{Field::Depth, Field::Sog}));
        QCOMPARE(v.slotList[int(SlotId::BL)].sizeMm, 6.0);
        QCOMPARE(v.slotList[int(SlotId::BR)].sizeMm, 25.0);
        QCOMPARE(v.slotList[int(SlotId::Top)].sizeMm, 33.3);
    }

    void loadClampsNameAndShort() {
        const QString long30 = QStringLiteral("abcdefghijklmnopqrstuvwxyz0123");
        QCOMPARE(viewFromJson(QJsonObject{{"name", long30}}).name, long30.left(24));
        QCOMPARE(viewFromJson(QJsonObject{{"name", "X"}, {"short", "ABCDEFGH"}}).shortName, QStringLiteral("ABCDEF"));
        QCOMPARE(viewFromJson(QJsonObject{{"name", "Trolling"}, {"short", ""}}).shortName, QStringLiteral("Trolli"));
        QCOMPARE(viewFromJson(QJsonObject{{"name", ""}}).name, QStringLiteral("View"));
    }

    void layoutAndFieldPadding() {
        const View a = viewFromJson(parse(R"({"cells":{"layout":"2x3:0,0,1,3;1,0,1,3","fields":["depth","sog"]}})"));
        QCOMPARE(a.cells.layout, kTwoCols);
        const View b = viewFromJson(parse(R"({"cells":{"layout":"2x2:0,0,1,1;1,0,1,1;0,1,1,1;1,1,1,1","fields":["depth"]}})"));
        QCOMPARE(b.cells.fields, (QList<Field>{Field::Depth, Field::Sog, Field::Stw, Field::Cog}));
    }

    void emptyObjectDefaults() {
        const View v = viewFromJson(QJsonObject{});
        QCOMPARE(v.name, QStringLiteral("View"));
        QCOMPARE(v.shortName, QStringLiteral("View"));
        QCOMPARE(v.icon, QStringLiteral("anchor"));
    }

    void shortAndDuplicateNames() {
        QCOMPARE(shortFromName("View 12"), QStringLiteral("View12"));
        QCOMPARE(shortFromName("Navigation"), QStringLiteral("Naviga"));
        QCOMPARE(shortFromName("   "), QStringLiteral("View"));
        QCOMPARE(duplicateName(QString(24, 'a')).size(), 24);
        QCOMPARE(duplicateName("Fishing"), QStringLiteral("Fishing 2"));
    }

    void plan3Conversion() {
        const QJsonArray slotsJson = parseArray(R"([{"id":"TL","on":true,"field":"pos","size":"medium"},
            {"id":"Top","on":true,"field":"time","size":"small"}])");
        QList<View> v = viewsFromPlan3(slotsJson, {"depth", "sog", "wtemp", "stw"}, 5);
        QCOMPARE(v.size(), 3);
        QCOMPARE(v[0].slotList[int(SlotId::TL)], (ViewSlot{SlotId::TL, true, Field::Position, 14}));
        QCOMPARE(v[0].slotList[int(SlotId::Top)], (ViewSlot{SlotId::Top, true, Field::Time, 8}));
        QCOMPARE(v[0].slotList[int(SlotId::TR)], (ViewSlot{SlotId::TR, true, Field::Sog, 25}));
        QCOMPARE(v[2].cells.layout, QStringLiteral("2x2:0,0,1,1;1,0,1,1;0,1,1,1;1,1,1,1"));
        QCOMPARE(v[2].cells.fields, (QList<Field>{Field::Depth, Field::Sog, Field::WaterTemp, Field::Stw}));

        v = viewsFromPlan3(slotsJson, {"depth", "cog", "rpm"}, 5);
        QCOMPARE(v[2].cells.layout, QStringLiteral("3x2:0,0,1,2;1,0,1,2;2,0,1,2"));
        QCOMPARE(v[2].cells.fields, (QList<Field>{Field::Depth, Field::Cog, Field::Rpm}));
        for (const View& x : v) QCOMPARE(viewFromJson(viewToJson(x)), x);

        v = viewsFromPlan3(slotsJson, {"depth"}, 5);
        QCOMPARE(v[2].cells.layout, kTwoCols);
        QCOMPARE(v[2].cells.fields, (QList<Field>{Field::Depth, Field::Sog}));

        v = viewsFromPlan3(slotsJson, {"warp", "sog"}, 5);
        QCOMPARE(v[2].cells.fields, (QList<Field>{Field::Depth, Field::Sog}));
        for (const View& x : v) QCOMPARE(viewFromJson(viewToJson(x)), x);

        v = viewsFromPlan3(slotsJson, {"depth", "sog", "stw", "cog", "hdg"}, 5);
        QCOMPARE(v[2].cells.fields.size(), 4);

        for (const View& x : v) QCOMPARE(viewFromJson(viewToJson(x)), x);
    }

    void favoriteKeyRoundTrip() {
        View v;
        v.favorite = true;
        const QJsonObject o = viewToJson(v);
        QVERIFY(o.contains("favorite"));
        QVERIFY(!o.contains("favourite"));
        QVERIFY(viewFromJson(QJsonObject{{"favourite", true}}).favorite);
        QVERIFY(viewFromJson(o).favorite);
    }
    void favoriteCapacityValues() {
        QCOMPARE(favoriteCapacity(129.7), 5);
        QCOMPARE(favoriteCapacity(136), 5);
        QCOMPARE(favoriteCapacity(100), 3);
        QCOMPARE(favoriteCapacity(62), 1);
        QCOMPARE(favoriteCapacity(61), 0);
        QCOMPARE(favoriteCapacity(10), 0);
    }

    void iconNamesSixteenAnchorFirst() {
        QCOMPARE(iconNames().size(), 16);
        QCOMPARE(iconNames().first(), QStringLiteral("anchor"));
        QVERIFY(iconNames().contains("home"));
    }
};

QTEST_GUILESS_MAIN(TstViews)
#include "tst_views.moc"
