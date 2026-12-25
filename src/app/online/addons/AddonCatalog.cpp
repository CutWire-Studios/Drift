#include "app/online/addons/AddonCatalog.h"

#include "core/base/Json.h"

#include <algorithm>

template <>
struct glz::meta<drift::addon::CatalogEntry>
{
    using T = drift::addon::CatalogEntry;
    static constexpr auto modify = glz::object("requires", &T::requires_);
};

template <>
struct glz::meta<drift::addon::CatalogRequirement>
{
    using T = drift::addon::CatalogRequirement;
    static constexpr auto modify = glz::object("default", &T::default_);
};

namespace drift::addon {

namespace wire {

struct CatalogFile
{
    int schema{};
    QString revision;
    QList<CatalogCategory> categories;
    QList<CatalogCollection> collections;
    std::optional<std::vector<CatalogEntry>> entries;
};

struct IndexFile
{
    int schema{};
    std::optional<std::vector<RemoteAddon>> addons;
};

} // namespace wire

Expected<QList<RemoteAddon>> parseAddonIndex(QByteArrayView json)
{
    auto file = drift::json::readTolerant<wire::IndexFile>(json);
    if (!file)
        return std::unexpected(file.error());
    if (file->schema != 1 || !file->addons)
        return std::unexpected(QStringLiteral("not a store index of schema 1"));
    return QList<RemoteAddon>(file->addons->begin(), file->addons->end());
}

AddonCatalog AddonCatalog::parse(QByteArrayView json)
{
    AddonCatalog catalog;
    auto file = drift::json::readTolerant<wire::CatalogFile>(json);
    if (!file || file->schema != kSchema || !file->entries)
        return catalog;

    catalog.m_valid = true;
    catalog.m_revision = file->revision;
    catalog.m_categories = file->categories;
    catalog.m_collections = file->collections;
    for (CatalogEntry &entry : *file->entries) {
        if (entry.id.isEmpty() && entry.match.isEmpty())
            continue;
        const int index = int(catalog.m_entries.size());
        if (!entry.id.isEmpty())
            catalog.m_byId.insert(entry.id, index);
        if (!entry.match.isEmpty())
            catalog.m_globs.emplace_back(
                QRegularExpression(QRegularExpression::anchoredPattern(
                    QRegularExpression::wildcardToRegularExpression(entry.match))),
                index);
        catalog.m_entries.append(std::move(entry));
    }
    return catalog;
}

const CatalogEntry *AddonCatalog::entryFor(const QString &addonId) const
{
    const auto exact = m_byId.constFind(addonId);
    if (exact != m_byId.constEnd())
        return &m_entries.at(exact.value());
    for (const auto &[pattern, index] : m_globs) {
        if (pattern.match(addonId).hasMatch())
            return &m_entries.at(index);
    }
    return nullptr;
}

std::optional<QString> AddonCatalog::pickProvider(const CatalogRequirement &requirement,
                                                  const QList<IndexRow> &rows, const QString &platform)
{
    const auto available = [&](const QString &id) {
        return !id.isEmpty()
               && std::any_of(rows.cbegin(), rows.cend(), [&](const IndexRow &row) { return row.id == id; });
    };

    const QString &id = requirement.id;
    if (!id.isEmpty())
        return available(id) ? std::optional<QString>(id) : std::nullopt;

    const QString preferred = requirement.prefer.value(platform);
    if (available(preferred))
        return preferred;
    const QString fallback = requirement.default_.value_or(QString());
    if (available(fallback))
        return fallback;
    for (const IndexRow &row : rows) {
        if (row.kinds.contains(requirement.kind))
            return row.id;
    }
    return std::nullopt;
}

AddonCatalog::Plan AddonCatalog::resolve(const QStringList &requested, const QList<IndexRow> &rows,
                                         const QSet<QString> &installedIds,
                                         const QSet<QString> &installedKinds,
                                         const QString &platform) const
{
    Plan plan;
    QSet<QString> done;
    QSet<QString> visiting;
    const QSet<QString> requestedSet(requested.cbegin(), requested.cend());

    const auto kindsOf = [&](const QString &id) {
        for (const IndexRow &row : rows) {
            if (row.id == id)
                return row.kinds;
        }
        return QStringList();
    };

    const auto visit = [&](auto &&self, const QString &id) -> void {
        if (done.contains(id) || visiting.contains(id))
            return;
        visiting.insert(id);

        const CatalogEntry *entry = entryFor(id);
        const QList<CatalogRequirement> requirements = entry ? entry->requires_ : QList<CatalogRequirement>();
        for (const CatalogRequirement &requirement : requirements) {
            const QString &reason = requirement.reason;
            const QString &wantedId = requirement.id;
            const QString &kind = requirement.kind;

            QString dependency;
            if (!wantedId.isEmpty()) {
                if (installedIds.contains(wantedId))
                    continue;
                dependency = wantedId;
            } else {
                if (installedKinds.contains(kind))
                    continue;
                // Something already planned, or about to be (a later requested id), provides it.
                for (const QString &candidate : plan.ids + requested) {
                    if (candidate != id && kindsOf(candidate).contains(kind)) {
                        dependency = candidate;
                        break;
                    }
                }
            }

            const bool planned = !dependency.isEmpty() && (done.contains(dependency)
                                                           || requestedSet.contains(dependency));
            if (!planned) {
                const auto picked = pickProvider(requirement, rows, platform);
                if (!picked) {
                    plan.missing.append({id, wantedId.isEmpty() ? kind : wantedId});
                    continue;
                }
                dependency = *picked;
                if (installedIds.contains(dependency))
                    continue;
            }

            self(self, dependency);
            if (!done.contains(dependency))
                continue; // a cycle back to an addon still being visited
            if (!plan.needs[id].contains(dependency))
                plan.needs[id].append(dependency);
            if (!requestedSet.contains(dependency)) {
                const bool known = std::any_of(plan.added.cbegin(), plan.added.cend(),
                                               [&](const Added &a) { return a.id == dependency; });
                if (!known)
                    plan.added.append({dependency, id, reason});
            }
        }

        visiting.remove(id);
        done.insert(id);
        plan.ids.append(id);
    };

    for (const QString &id : requested)
        visit(visit, id);
    return plan;
}

} // namespace drift::addon
