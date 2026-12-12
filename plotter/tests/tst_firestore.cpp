#include "core/Firestore.h"
#include <QJsonArray>
#include <QtTest>

namespace {

Catch fullCatch() {
    Catch c;
    c.id = "3f2a9c1e-0000-4000-8000-000000000001";
    c.time = "2026-12-06T18:30:15.250Z";
    c.lat = 48.0;
    c.lon = -122.4396;
    c.species = "Chinook";
    c.outcome = "retained";
    c.hasPhoto = true;
    c.photoVersion = "v7";
    c.photoRemoved = "v3";
    c.deviceId = "boat-1";
    c.updatedAt = 1796581815250;
    c.model = QJsonObject{{"areaId", "A9"}, {"score", 0.75}, {"state", "good"}, {"modelTime", "2026-12-06T18:00:00Z"}};
    return c;
}

QJsonObject docOf(const QJsonObject& fields) { return {{"name", "projects/p/databases/(default)/documents/users/u/x"}, {"fields", fields}}; }

} // namespace

class TstFirestore : public QObject {
    Q_OBJECT
private slots:
    void liveCatchRoundTrip() {
        const Catch c = fullCatch();
        qint64 srv = -1;
        const auto back = fs::catchFromDoc(docOf(fs::catchFields(c)), &srv);
        QVERIFY(back);
        QCOMPARE(*back, c);
        QCOMPARE(srv, 0);
        Catch bare = c; // no accuracy, species, outcome, photo, model
        bare.species = bare.outcome = bare.photoVersion = bare.photoRemoved = "";
        bare.hasPhoto = false;
        bare.model = {};
        const auto b2 = fs::catchFromDoc(docOf(fs::catchFields(bare)), nullptr);
        QVERIFY(b2);
        QCOMPARE(*b2, bare);
    }
    void nullsAreNullValue() {
        Catch c = fullCatch();
        c.species = "";
        c.model = {};
        const QJsonObject f = fs::catchFields(c);
        QCOMPARE(f["species"].toObject(), (QJsonObject{{"nullValue", QJsonValue::Null}}));
        QCOMPARE(f["model"].toObject(), (QJsonObject{{"nullValue", QJsonValue::Null}}));
        QCOMPARE(f["accuracy"].toObject(), (QJsonObject{{"nullValue", QJsonValue::Null}}));
        QCOMPARE(f["deleted"].toObject()["booleanValue"].toBool(true), false);
        QStringList keys = f.keys();
        keys.sort();
        QCOMPARE(keys, (QStringList{"accuracy", "deleted", "deviceId", "hasPhoto", "id", "lat", "lon", "model", "outcome",
                                    "photoRemoved", "photoVersion", "species", "time", "updatedAt"}));
    }
    void tombstoneHasOnlyRuleKeys() {
        QStringList keys = fs::tombstoneFields(fullCatch()).keys();
        keys.sort();
        QCOMPARE(keys, (QStringList{"deleted", "deviceId", "id", "updatedAt"}));
        QCOMPARE(fs::tombstoneFields(fullCatch())["deleted"].toObject()["booleanValue"].toBool(), true);
        const auto back = fs::catchFromDoc(docOf(fs::tombstoneFields(fullCatch())), nullptr);
        QVERIFY(back && back->deleted);
        QCOMPARE(back->updatedAt, fullCatch().updatedAt);
    }
    void photoRemovedCarried() {
        QCOMPARE(fs::catchFields(fullCatch())["photoRemoved"].toObject()["stringValue"].toString(), QString("v3"));
    }
    void integerTyping() {
        const QJsonObject f = fs::catchFields(fullCatch());
        QCOMPARE(f["updatedAt"].toObject()["integerValue"], QJsonValue("1796581815250"));
        QVERIFY(f["lat"].toObject().contains("doubleValue"));
        QCOMPARE(f["lat"].toObject()["doubleValue"].toDouble(), 48.0);
        QVERIFY(f["model"].toObject()["mapValue"].toObject()["fields"].toObject()["score"].toObject().contains("doubleValue"));
    }
    void chunkFieldsShape() {
        fs::Chunk c;
        c.deviceId = "boat-1";
        c.start = 1000;
        c.end = 1002;
        c.points = {{1000, 48.1, -122.1}, {1001, 48.10001, -122.10001}, {1002, 48.2, -122.2}};
        QCOMPARE(c.id(), QString("boat-1-1000"));
        const QJsonObject f = fs::chunkFields(c);
        QCOMPARE(f["n"].toObject()["integerValue"], QJsonValue("3"));
        QCOMPARE(f["start"].toObject()["integerValue"], QJsonValue("1000"));
        QCOMPARE(f["end"].toObject()["integerValue"], QJsonValue("1002"));
        const QJsonArray v = f["points"].toObject()["arrayValue"].toObject()["values"].toArray();
        QCOMPARE(v.size(), 9);
        QCOMPARE(v[0].toObject()["integerValue"], QJsonValue("1000"));
        QVERIFY(v[1].toObject().contains("doubleValue"));
        const auto back = fs::chunkFromDoc(docOf(f), nullptr);
        QVERIFY(back);
        QCOMPARE(*back, c);
    }
    void phoneDocDecodes() {
        // As the wa-creel phone (Firebase JS SDK setDoc, read over REST) writes it: a whole-number lat is
        // an integerValue, accuracy is a double, the server time is a timestampValue with microseconds.
        const QByteArray json = R"({
          "name": "projects/wa-creel/databases/(default)/documents/users/u1/catches/c1",
          "fields": {
            "id": {"stringValue": "c1"},
            "time": {"stringValue": "2026-12-06T18:30:15.250Z"},
            "lat": {"integerValue": "48"},
            "lon": {"doubleValue": -122.5},
            "accuracy": {"doubleValue": 12.5},
            "species": {"stringValue": "Coho"},
            "outcome": {"nullValue": null},
            "hasPhoto": {"booleanValue": false},
            "deviceId": {"stringValue": "phone-9"},
            "updatedAt": {"integerValue": "1796581815250"},
            "photoVersion": {"nullValue": null},
            "photoRemoved": {"nullValue": null},
            "model": {"mapValue": {"fields": {"areaId": {"stringValue": "A9"}, "score": {"integerValue": "1"},
                                              "state": {"stringValue": "good"}, "modelTime": {"nullValue": null}}}},
            "deleted": {"booleanValue": false},
            "serverUpdatedAt": {"timestampValue": "2026-12-06T18:30:16.123456Z"}
          },
          "createTime": "2026-12-06T18:30:16.123456Z", "updateTime": "2026-12-06T18:30:16.123456Z"})";
        qint64 srv = 0;
        const auto c = fs::catchFromDoc(QJsonDocument::fromJson(json).object(), &srv);
        QVERIFY(c);
        QCOMPARE(c->id, QString("c1"));
        QCOMPARE(c->lat, 48.0);
        QCOMPARE(c->lon, -122.5);
        QCOMPARE(*c->accuracy, 12.5);
        QCOMPARE(c->species, QString("Coho"));
        QCOMPARE(c->outcome, QString());
        QCOMPARE(c->updatedAt, qint64(1796581815250));
        QCOMPARE(c->model["score"].toDouble(), 1.0);
        QCOMPARE(c->model["areaId"].toString(), QString("A9"));
        QCOMPARE(srv, QDateTime(QDate(2026, 12, 6), QTime(18, 30, 16, 123), QTimeZone::UTC).toMSecsSinceEpoch());
    }
    void timestampRoundTrip() {
        const qint64 ms = 1796581815250;
        QCOMPARE(fs::timestampText(ms), QString("2026-12-06T18:30:15.250Z"));
        QCOMPARE(fs::timestampMs(fs::timestampText(ms)), ms);
        QCOMPARE(fs::timestampMs("2026-12-06T18:30:15Z"), ms - 250);
    }
    void updateWriteTransform() {
        const QString name = "projects/p/databases/(default)/documents/users/u/catches/c1";
        const QJsonObject plain = fs::updateWrite(name, {}, false);
        QVERIFY(!plain.contains("updateTransforms"));
        QVERIFY(!plain.contains("currentDocument"));
        const QJsonObject w = fs::updateWrite(name, fs::catchFields(fullCatch()), true, false);
        QCOMPARE(w["update"].toObject()["name"].toString(), name);
        QCOMPARE(w["updateTransforms"].toArray(),
                 (QJsonArray{QJsonObject{{"fieldPath", "serverUpdatedAt"}, {"setToServerValue", "REQUEST_TIME"}}}));
        QCOMPARE(w["currentDocument"].toObject(), (QJsonObject{{"exists", false}}));
    }
    void incrementWriteShape() {
        const QJsonObject w = fs::incrementWrite("projects/p/databases/(default)/documents/users/u", "trackPointCount", 40);
        QVERIFY(!w["update"].toObject().contains("fields"));
        QVERIFY(w["updateMask"].toObject()["fieldPaths"].toArray().isEmpty());
        const QJsonObject t = w["updateTransforms"].toArray().at(0).toObject();
        QCOMPARE(t["fieldPath"].toString(), QString("trackPointCount"));
        QCOMPARE(t["increment"].toObject()["integerValue"], QJsonValue("40"));
    }
    void sinceQueryBody() {
        const QJsonObject q = fs::sinceQuery("catches", 1796581815250, 300)["structuredQuery"].toObject();
        QCOMPARE(q["from"].toArray().at(0).toObject()["collectionId"].toString(), QString("catches"));
        const QJsonObject f = q["where"].toObject()["fieldFilter"].toObject();
        QCOMPARE(f["op"].toString(), QString("GREATER_THAN"));
        QCOMPARE(f["field"].toObject()["fieldPath"].toString(), QString("serverUpdatedAt"));
        QCOMPARE(f["value"].toObject()["timestampValue"].toString(), QString("2026-12-06T18:30:15.250Z"));
        const QJsonObject o = q["orderBy"].toArray().at(0).toObject();
        QCOMPARE(o["field"].toObject()["fieldPath"].toString(), QString("serverUpdatedAt"));
        QCOMPARE(o["direction"].toString(), QString("ASCENDING"));
        QCOMPARE(q["limit"].toInt(), 300);
    }
};

QTEST_GUILESS_MAIN(TstFirestore)
#include "tst_firestore.moc"
