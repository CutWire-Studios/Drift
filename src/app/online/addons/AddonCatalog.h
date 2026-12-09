#pragma once

#include "core/base/Expected.h"

#include <QByteArrayView>
#include <QHash>
#include <QList>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

namespace drift::addon {

// One row of the store index (drift-addons' packer/publish.py), the addons this platform may see.
struct RemoteAddonProvide
{
    QString kind;
    int items{};
};

struct RemoteAddon
{
    QString id;
    QString version;
    QString name;
    QString description;
    QString details;
    QString author;
    QString license;
    QString kind;
    QString minAppVersion;
    std::optional<QString> url;
    QList<RemoteAddonProvide> provides;
    QStringList platforms;
    double installedSize{};
    double downloadSize{};
};

// Unknown fields are ignored; a `schema` other than 1 or a missing `addons` list is an error.
[[nodiscard]] Expected<QList<RemoteAddon>> parseAddonIndex(QByteArrayView json);

struct CatalogRequirement
{
    QString id;
    QString kind;
    QString reason;
    // platform key -> addon id
    QMap<QString, QString> prefer;
    // The packer writes an explicit null when there is no default.
    std::optional<QString> default_;
};

struct CatalogRecommendation
{
    QString id;
    QString reason;
};

struct CatalogImage
{
    QString src;
    QString caption;
    int width{};
    int height{};
};

struct CatalogUnlock
{
    QString label;
    QString location;
};

struct CatalogLink
{
    QString label;
    QString url;
};

struct CatalogEntry
{
    QString id;
    QString match;
    QString name;
    QString description;
    QString details;
    QString tagline;
    QString summary;
    QString icon;
    QString accent;
    QStringList categories;
    QStringList useCases;
    QStringList howTo;
    QStringList keywords;
    QList<CatalogUnlock> unlocks;
    QList<CatalogRequirement> requires_;
    QList<CatalogRecommendation> recommends;
    QList<CatalogImage> images;
    QList<CatalogLink> links;
    bool hidden{};
    int order = 1000;
};

struct CatalogCategory
{
    QString id;
    QString title;
    QString subtitle;
    QString icon;
    int order{};
};

struct CatalogCollection
{
    QString id;
    QString title;
    QStringList addons;
};

// The store metadata compiled by drift-addons' packer/catalog.py: categories, shelves and one
// entry per addon (or per platform family via `match`). Pure data, no network — AddonManager
// owns fetching and caching. Unknown fields are ignored; a `schema` other than 1 is rejected.
class AddonCatalog
{
public:
    static constexpr int kSchema = 1;

    // What the resolver needs to know about an addon the store offers on this platform.
    struct IndexRow
    {
        QString id;
        QStringList kinds;
    };

    struct Added
    {
        QString id;
        QString forId;
        QString reason;
    };

    struct Missing
    {
        QString forId;
        QString requirement; // an addon id, or a kind no available addon provides
    };

    struct Plan
    {
        // Dependencies before dependents, deduplicated, requested order otherwise kept.
        QStringList ids;
        QList<Added> added;
        QList<Missing> missing;
        // id -> the ids in `ids` it must wait for.
        QHash<QString, QStringList> needs;
    };

    static AddonCatalog parse(QByteArrayView json);

    bool valid() const { return m_valid; }
    QString revision() const { return m_revision; }
    const QList<CatalogCategory> &categories() const { return m_categories; }
    const QList<CatalogCollection> &collections() const { return m_collections; }

    // Exact id first, then the first `match` glob that fits. Null when the catalog has no entry.
    const CatalogEntry *entryFor(const QString &addonId) const;

    // The addon a `requires` item resolves to on this platform: its id, else prefer[platform],
    // else default, else the first row providing the kind. Nullopt when nothing qualifies.
    static std::optional<QString> pickProvider(const CatalogRequirement &requirement,
                                               const QList<IndexRow> &rows, const QString &platform);

    // Expands `requested` with whatever its catalog entries require. A kind requirement is met by
    // an installed kind or by another addon in the plan; installed ids are never added.
    Plan resolve(const QStringList &requested, const QList<IndexRow> &rows,
                 const QSet<QString> &installedIds, const QSet<QString> &installedKinds,
                 const QString &platform) const;

private:
    bool m_valid = false;
    QString m_revision;
    QList<CatalogCategory> m_categories;
    QList<CatalogCollection> m_collections;
    QList<CatalogEntry> m_entries;
    QHash<QString, int> m_byId;
    std::vector<std::pair<QRegularExpression, int>> m_globs;
};

} // namespace drift::addon
