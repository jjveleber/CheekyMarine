#pragma once
#include <QByteArray>
#include <QImage>
#include <QJsonObject>
#include <QJsonValue>
#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QString>
#include "core/Geo.h"

// The chart controller's view of the map. The app implements it over QMapLibre::Map
// (MapLibreChartMap); tests use a fake. A style load drops every runtime image, source and layer.
class ChartMap : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

    // May emit styleLoaded() synchronously, inside the call.
    virtual void setStyleJson(const QByteArray& style) = 0;
    virtual void setLayerFilter(const QString& layer, const QJsonValue& filter) = 0;
    // Sets a layer's paint property; a null value resets it to the style default.
    virtual void setPaintProperty(const QString& layer, const QString& property, const QJsonValue& value) = 0;
    // Same for a layout property (line-cap is layout, so a paint call cannot change it).
    virtual void setLayoutProperty(const QString& layer, const QString& property, const QJsonValue& value) = 0;
    // Creates the GeoJSON source on the first call after a style load, then updates its data.
    virtual void setGeoJson(const QString& source, const QJsonObject& featureCollection) = 0;
    virtual void addImage(const QString& id, const QImage& image) = 0;
    // `layer` is a style layer object including "id"; it goes below layer `beforeId`, or above every
    // existing layer when `beforeId` is "".
    virtual void addLayer(const QJsonObject& layer, const QString& beforeId) = 0;
    void addLayer(const QJsonObject& layer) { addLayer(layer, QString()); }
    virtual void setCamera(double lat, double lon, double zoom, double bearingDeg) = 0;
    // Changes the zoom only (centre and bearing kept).
    virtual void setZoom(double zoom) = 0;
    // Zoom on MapLibre's 512 px world scale (the scale of metresPerPixel).
    virtual double zoom() const = 0;
    // Height of the map viewport in item pixels.
    virtual double viewportHeight() const = 0;
    // Screen position, in item pixels, of a coordinate.
    virtual QPointF toScreen(double lat, double lon) const = 0;
    // The coordinate at a screen position in item pixels (the inverse of toScreen).
    virtual LatLon toCoordinate(QPointF px) const = 0;
    // The box around the four viewport corners, in degrees: x west, y south, width and height (a
    // rotated map is covered).
    virtual QRectF visibleBounds() const = 0;

signals:
    void styleLoaded();
    void userGesture(); // a pan by the user (zoom gestures keep follow mode)
    void cameraChanged(); // any center, zoom or bearing change, by the user or by code
    void viewportChanged(); // the viewport size changed (viewportHeight() is the new one)
};
