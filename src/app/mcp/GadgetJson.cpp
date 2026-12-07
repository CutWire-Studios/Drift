#include "app/mcp/GadgetJson.h"

#include <QMetaProperty>
#include <QMetaSequence>

namespace drift::mcp {

namespace {

QVariant valueToVariant(const QVariant &value)
{
    const QMetaType type = value.metaType();
    if (type.flags() & QMetaType::IsGadget)
        return gadgetToVariant(type.metaObject(), value.constData());
    // QString and QStringList are sequences to the meta-type system too, and a QVariantList is
    // already in the shape wanted. Any other registered sequential container (every QList<T>)
    // converts to a QVariantList, which is the test QMetaSequence::Iterable documents.
    const int id = type.id();
    if (id == QMetaType::QString || id == QMetaType::QStringList || id == QMetaType::QVariantList
        || !value.canConvert<QVariantList>())
        return value;

    const QMetaSequence::Iterable items = value.value<QMetaSequence::Iterable>();
    const QMetaType elementType = items.metaContainer().valueMetaType();
    const QMetaObject *element = (elementType.flags() & QMetaType::IsGadget) ? elementType.metaObject() : nullptr;
    const int keyInfo = element ? element->indexOfClassInfo("DriftJsonKey") : -1;
    if (keyInfo >= 0) {
        const QString keyField = QString::fromLatin1(element->classInfo(keyInfo).value());
        QVariantMap out;
        for (const QVariant &item : items) {
            QVariantMap entry = valueToVariant(item).toMap();
            // Taken in its own statement: as an argument beside `entry` the evaluation order is
            // unspecified, and the entry could be copied before the key was taken out of it.
            const QString key = entry.take(keyField).toString();
            out.insert(key, entry);
        }
        return out;
    }
    QVariantList out;
    for (const QVariant &item : items)
        out.append(valueToVariant(item));
    return out;
}

} // namespace

QVariant gadgetToVariant(const QMetaObject *metaObject, const void *gadget)
{
    QVariantMap out;
    for (int i = metaObject->propertyOffset(); i < metaObject->propertyCount(); ++i) {
        const QMetaProperty property = metaObject->property(i);
        out.insert(QString::fromLatin1(property.name()), valueToVariant(property.readOnGadget(gadget)));
    }
    return out;
}

void gadgetPatchFromJson(const QMetaObject *metaObject, void *gadget, const QJsonObject &patch)
{
    for (int i = metaObject->propertyOffset(); i < metaObject->propertyCount(); ++i) {
        const QMetaProperty property = metaObject->property(i);
        const auto it = patch.constFind(QLatin1String(property.name()));
        if (it == patch.constEnd())
            continue;
        const QMetaType type = property.metaType();
        if ((type.flags() & QMetaType::IsGadget) && it->isObject()) {
            QVariant nested = property.readOnGadget(gadget);
            gadgetPatchFromJson(type.metaObject(), nested.data(), it->toObject());
            property.writeOnGadget(gadget, nested);
            continue;
        }
        property.writeOnGadget(gadget, it->toVariant());
    }
}

} // namespace drift::mcp
