#pragma once

#include <QJsonObject>
#include <QList>
#include <QMetaObject>
#include <QVariant>

namespace drift::mcp {

// A gadget as the QVariantMap a hand-written producer would build: every property the gadget
// declares itself (from propertyOffset(), READ accessors included) under its own name. Nested
// gadgets become maps; a QList of anything becomes a QVariantList, except a list whose element
// gadget declares Q_CLASSINFO("DriftJsonKey", "<field>"), which becomes a map keyed by that field
// (the field itself left out of each value).
QVariant gadgetToVariant(const QMetaObject *metaObject, const void *gadget);

template<typename T>
QVariant gadgetToVariant(const T &gadget)
{
    return gadgetToVariant(&T::staticMetaObject, &gadget);
}

template<typename T>
QVariantList gadgetListToVariant(const QList<T> &items)
{
    QVariantList out;
    out.reserve(items.size());
    for (const T &item : items)
        out.append(gadgetToVariant(item));
    return out;
}

template<typename T>
QJsonObject gadgetToJson(const T &gadget)
{
    return QJsonObject::fromVariantMap(gadgetToVariant(gadget).toMap());
}

// Writes the properties named in `patch` and leaves the rest as they are; a nested gadget given as
// an object is patched the same way rather than replaced. For MCP ops that take partial updates.
void gadgetPatchFromJson(const QMetaObject *metaObject, void *gadget, const QJsonObject &patch);

} // namespace drift::mcp
