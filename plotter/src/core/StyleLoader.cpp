#include "core/StyleLoader.h"
#include <QDir>
#include <QJsonArray>
#include <QJsonValue>
#include <QStringList>

std::expected<QString, QString> tileUrl(const QString& absMbtilesPath) {
    if (!QDir::isAbsolutePath(absMbtilesPath))
        return std::unexpected(QStringLiteral("tile path is not absolute: ") + absMbtilesPath);
    if (absMbtilesPath.contains(QLatin1Char('?')) || absMbtilesPath.contains(QLatin1Char('%')))
        return std::unexpected(QStringLiteral("tile path contains '?' or '%': ") + absMbtilesPath);
    return QStringLiteral("mbtiles://") + absMbtilesPath;
}

namespace {
const QStringList kSourceNames{"enc", "bathy", "dem", "bathy-coarse", "dem-coarse"};
}

std::expected<QJsonObject, QString> rewriteStyle(QJsonObject style, const QString& packDir,
                                                 const QHash<QString, QString>& sourceFiles) {
    const QString prefix = QStringLiteral("mbtiles://");
    QJsonObject sources = style.value(QStringLiteral("sources")).toObject();
    for (auto it = sources.begin(); it != sources.end(); ++it) {
        const QString name = it.key();
        if (!kSourceNames.contains(name))
            return std::unexpected(QStringLiteral("unknown source: ") + name);
        QJsonObject src = it.value().toObject();
        if (src.value(QStringLiteral("url")).toString() != prefix + name)
            return std::unexpected(QStringLiteral("source %1 url is not %2%1").arg(name, prefix));
        const auto file = sourceFiles.constFind(name);
        if (file == sourceFiles.constEnd())
            return std::unexpected(QStringLiteral("source %1 needs a pack that is not there").arg(name));
        auto url = tileUrl(*file);
        if (!url) return std::unexpected(url.error());
        src[QStringLiteral("url")] = *url;
        it.value() = src;
    }
    style[QStringLiteral("sources")] = sources;

    if (style.contains(QStringLiteral("sprite"))) {
        const QString sprite = style.value(QStringLiteral("sprite")).toString();
        const QString sp = QStringLiteral("pack://sprites/");
        const QString leaf = sprite.mid(sp.size());
        if (!sprite.startsWith(sp) || leaf.isEmpty() || leaf.contains(QLatin1Char('/')))
            return std::unexpected(QStringLiteral("unexpected sprite value: ") + sprite);
        style[QStringLiteral("sprite")] = QStringLiteral("file://") + packDir + QStringLiteral("/sprites/") + leaf;
    }
    if (style.contains(QStringLiteral("glyphs"))) {
        const QString glyphs = style.value(QStringLiteral("glyphs")).toString();
        if (glyphs != QLatin1String("pack://glyphs/{fontstack}/{range}.pbf"))
            return std::unexpected(QStringLiteral("unexpected glyphs value: ") + glyphs);
        style[QStringLiteral("glyphs")] =
            QStringLiteral("file://") + packDir + QStringLiteral("/glyphs/{fontstack}/{range}.pbf");
    }
    return style;
}

namespace {
// MapLibre's rule (mbgl style/conversion/filter.cpp isExpression, from mapbox-gl-js): whether a filter
// is read as an expression or as legacy syntax.
bool isExpressionFilter(const QJsonValue& f) {
    const QJsonArray a = f.toArray();
    if (!f.isArray() || a.isEmpty() || !a[0].isString()) return false;
    const QString op = a[0].toString();
    if (op == QLatin1String("has"))
        return a.size() >= 2 && a[1].isString() && a[1].toString() != QLatin1String("$id")
               && a[1].toString() != QLatin1String("$type");
    if (op == QLatin1String("!in") || op == QLatin1String("!has") || op == QLatin1String("none")) return false;
    if (op == QLatin1String("in")) return a.size() >= 3 && (!a[1].isString() || a[2].isArray());
    if (op == QLatin1String("==") || op == QLatin1String("!=") || op == QLatin1String(">") || op == QLatin1String(">=")
        || op == QLatin1String("<") || op == QLatin1String("<="))
        return a.size() != 3 || a[1].isArray() || a[2].isArray();
    if (op == QLatin1String("any") || op == QLatin1String("all")) {
        for (qsizetype i = 1; i < a.size(); ++i)
            if (!isExpressionFilter(a[i]) && !a[i].isBool()) return false;
        return true;
    }
    return true;
}
} // namespace

QJsonObject skipPointsInLineLayers(QJsonObject style) {
    const QJsonArray guard{QStringLiteral("!="), QJsonArray{QStringLiteral("geometry-type")}, QStringLiteral("Point")};
    // A legacy filter takes the legacy guard: an "all" with a legacy child is read as legacy throughout.
    const QJsonArray legacyGuard{QStringLiteral("!="), QStringLiteral("$type"), QStringLiteral("Point")};
    QJsonArray layers = style.value(QStringLiteral("layers")).toArray();
    for (auto it = layers.begin(); it != layers.end(); ++it) {
        QJsonObject layer = it->toObject();
        if (layer.value(QStringLiteral("type")).toString() != QLatin1String("line")) continue;
        const QJsonValue filter = layer.value(QStringLiteral("filter"));
        layer[QStringLiteral("filter")] =
            filter.isUndefined() || filter.isNull()
                ? guard
                : QJsonArray{QStringLiteral("all"), isExpressionFilter(filter) ? guard : legacyGuard, filter};
        *it = layer;
    }
    style[QStringLiteral("layers")] = layers;
    return style;
}
