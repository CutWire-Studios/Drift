#include "engine/render2d/text/fonts/SkiaFontCollection.h"

#include "engine/render2d/text/fonts/SkiaFonts.h"

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>

#include <vector>

#include "include/core/SkData.h"
#include "include/core/SkFontArguments.h"
#include "include/core/SkFontParameters.h"
#include "include/core/SkFontMgr.h"
#include "modules/skparagraph/include/TypefaceFontProvider.h"

namespace drift::skia {

namespace {

struct Entry
{
    QString alias;
    QString path;
    sk_sp<SkTypeface> typeface;
};

QList<Entry> g_entries[4];
struct BaseInfo
{
    sk_sp<SkTypeface> typeface;
    std::optional<WeightAxis> axis;
};
QHash<QString, BaseInfo> g_bases;
QSet<QString> g_instanceAliases;

constexpr SkFourByteTag kWght = SkSetFourByteTag('w', 'g', 'h', 't');

std::optional<WeightAxis> axisOf(const sk_sp<SkTypeface> &typeface)
{
    if (!typeface)
        return std::nullopt;
    const int count = typeface->getVariationDesignParameters({});
    if (count <= 0)
        return std::nullopt;
    std::vector<SkFontParameters::Variation::Axis> axes;
    axes.resize(size_t(count));
    if (typeface->getVariationDesignParameters(axes) != count)
        return std::nullopt;
    for (const auto &axis : axes) {
        if (axis.tag == kWght && axis.max > axis.min)
            return WeightAxis{qRound(axis.min), qRound(axis.max), qRound(axis.def)};
    }
    return std::nullopt;
}

// Instances derive from the registered fonts, so any change to those drops them and the bases.
void dropDerived()
{
    g_entries[int(FontGroup::Instance)].clear();
    g_instanceAliases.clear();
    g_bases.clear();
}

const BaseInfo &baseFor(const QString &name)
{
    const auto cached = g_bases.constFind(name);
    if (cached != g_bases.constEnd())
        return *cached;
    BaseInfo info;
    bool registered = false;
    for (const QList<Entry> &group : g_entries) {
        for (const Entry &entry : group) {
            if (entry.alias != name)
                continue;
            registered = true;
            if (auto axis = axisOf(entry.typeface)) {
                info = {entry.typeface, axis};
                break;
            }
        }
        if (info.axis)
            break;
    }
    if (!registered) {
        // Not shipped with the app, so it is a platform family; the user's own fonts shadow those.
        sk_sp<SkTypeface> match = systemFontMgr()->matchFamilyStyle(name.toUtf8().constData(), SkFontStyle());
        if (auto axis = axisOf(match))
            info = {match, axis};
    }
    return *g_bases.insert(name, info);
}
sk_sp<::skia::textlayout::TypefaceFontProvider> g_provider;
sk_sp<::skia::textlayout::FontCollection> g_collection;

void applyProvider()
{
    dropDerived();
    g_provider = sk_make_sp<::skia::textlayout::TypefaceFontProvider>();
    for (const QList<Entry> &group : g_entries) {
        for (const Entry &entry : group)
            g_provider->registerTypeface(entry.typeface, SkString(entry.alias.toUtf8().constData()));
    }
    if (g_collection) {
        g_collection->setAssetFontManager(g_provider);
        g_collection->clearCaches();
    }
}

// A new registration can shadow what a base or an instance was derived from. The provider cannot
// drop single entries, so it is rebuilt when instances exist.
void invalidateDerived()
{
    if (g_instanceAliases.isEmpty())
        g_bases.clear();
    else
        applyProvider();
}

} // namespace

std::recursive_mutex &textLayoutMutex()
{
    static std::recursive_mutex mutex;
    return mutex;
}

void registerFontFile(FontGroup group, const QString &path, const QString &alias)
{
    std::lock_guard lock(textLayoutMutex());
    sk_sp<SkTypeface> typeface = systemFontMgr()->makeFromFile(path.toUtf8().constData());
    if (!typeface)
        return;
    g_entries[int(group)].append({alias, path, typeface});
    if (g_provider)
        g_provider->registerTypeface(typeface, SkString(alias.toUtf8().constData()));
    if (g_collection)
        g_collection->clearCaches();
    invalidateDerived();
}

QStringList registerFontFaces(FontGroup group, const QString &path)
{
    std::lock_guard lock(textLayoutMutex());
    QStringList families;
    const QByteArray utf8 = path.toUtf8();
    // A collection has no face count in this API; the index past the last face yields null.
    for (int index = 0; index < 256; ++index) {
        sk_sp<SkTypeface> typeface = systemFontMgr()->makeFromFile(utf8.constData(), index);
        if (!typeface)
            break;
        SkString name;
        typeface->getFamilyName(&name);
        const QString alias = QString::fromUtf8(name.c_str());
        g_entries[int(group)].append({alias, path, typeface});
        if (g_provider)
            g_provider->registerTypeface(typeface, name);
        if (!families.contains(alias))
            families.append(alias);
    }
    if (g_collection)
        g_collection->clearCaches();
    invalidateDerived();
    return families;
}

void unregisterFontFile(FontGroup group, const QString &path)
{
    std::lock_guard lock(textLayoutMutex());
    QList<Entry> &entries = g_entries[int(group)];
    entries.removeIf([&](const Entry &entry) { return entry.path == path; });
    applyProvider();
}

void clearRegisteredFonts(FontGroup group)
{
    std::lock_guard lock(textLayoutMutex());
    g_entries[int(group)].clear();
    applyProvider();
}

std::optional<WeightAxis> weightAxis(const QString &name)
{
    std::lock_guard lock(textLayoutMutex());
    return baseFor(name).axis;
}

std::optional<WeightInstance> weightInstance(const QString &name, int weight)
{
    std::lock_guard lock(textLayoutMutex());
    const BaseInfo base = baseFor(name);
    if (!base.axis)
        return std::nullopt;
    const int clamped = qBound(base.axis->min, weight, base.axis->max);
    const QString alias = QStringLiteral("%1#wght%2").arg(name).arg(clamped);
    if (g_instanceAliases.contains(alias))
        return WeightInstance{alias, clamped};

    const SkFontArguments::VariationPosition::Coordinate coordinate{kWght, float(clamped)};
    SkFontArguments arguments;
    arguments.setVariationDesignPosition({&coordinate, 1});
    sk_sp<SkTypeface> clone = base.typeface->makeClone(arguments);
    if (!clone)
        return std::nullopt;
    g_instanceAliases.insert(alias);
    g_entries[int(FontGroup::Instance)].append({alias, QString(), clone});
    // No clearCaches(): nothing has asked the collection for this alias yet, so there is no stale
    // answer to drop, and a keyframed weight would otherwise flush the shaping caches every frame.
    if (g_provider)
        g_provider->registerTypeface(clone, SkString(alias.toUtf8().constData()));
    return WeightInstance{alias, clamped};
}

sk_sp<SkTypeface> registeredTypeface(const QString &alias)
{
    std::lock_guard lock(textLayoutMutex());
    for (const QList<Entry> &group : g_entries) {
        for (const Entry &entry : group) {
            if (entry.alias == alias)
                return entry.typeface;
        }
    }
    return nullptr;
}

sk_sp<::skia::textlayout::FontCollection> textFontCollection()
{
    std::lock_guard lock(textLayoutMutex());
    if (!g_collection) {
        g_collection = sk_make_sp<::skia::textlayout::FontCollection>();
        g_collection->setDefaultFontManager(systemFontMgr());
        g_collection->enableFontFallback();
        applyProvider();
    }
    return g_collection;
}

} // namespace drift::skia
