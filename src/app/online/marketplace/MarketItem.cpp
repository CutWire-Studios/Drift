#include "app/online/marketplace/MarketItem.h"

#include <QJsonArray>
#include <QVariant>

namespace {

QString text(const QJsonObject &object, const char *key)
{
    return object.value(QLatin1String(key)).toVariant().toString();
}

int number(const QJsonObject &object, const char *key)
{
    return object.value(QLatin1String(key)).toVariant().toInt();
}

} // namespace

MarketItem MarketItem::fromJson(const QJsonObject &object)
{
    MarketItem item;
    item.id = text(object, "id");
    item.source = text(object, "source");
    item.title = text(object, "title");
    item.subtitle = text(object, "subtitle");
    item.description = text(object, "description");
    item.thumbUrl = text(object, "thumbUrl");
    item.previewUrl = text(object, "previewUrl");
    item.mediaKind = text(object, "mediaKind");
    item.durationMs = object.value(QLatin1String("durationMs")).toVariant().toDouble();
    item.width = number(object, "width");
    item.height = number(object, "height");
    item.tags = object.value(QLatin1String("tags")).toVariant().toStringList();
    const QJsonObject license = object.value(QLatin1String("license")).toObject();
    item.license = {text(license, "name"), text(license, "url"), text(license, "attribution")};
    for (const QJsonValue &value : object.value(QLatin1String("variants")).toArray()) {
        const QJsonObject variant = value.toObject();
        item.variants.append({text(variant, "id"), text(variant, "label"), number(variant, "width"),
                              number(variant, "height"), text(variant, "mime"),
                              variant.value(QLatin1String("size")).toVariant().toDouble()});
    }
    item.webUrl = text(object, "webUrl");
    item.category = text(object, "category");
    item.minAppVersion = text(object, "minAppVersion");
    const QJsonObject extra = object.value(QLatin1String("extra")).toObject();
    item.extra.kind = text(extra, "kind");
    item.extra.categoryLabel = text(extra, "categoryLabel");
    item.extra.slotCount = int(extra.value(QLatin1String("slots")).toObject().size());
    item.extra.peaks = text(extra, "peaks");
    item.extra.provider = text(extra, "provider");
    item.extra.downloadable = !extra.contains(QLatin1String("downloadable"))
                              || extra.value(QLatin1String("downloadable")).toVariant().toBool();
    item.extra.creator = text(extra, "creator");
    item.extra.version = text(extra, "version");
    item.extra.minAppVersion = text(extra, "minAppVersion");
    item.json = object;
    return item;
}

#include "moc_MarketItem.cpp"
