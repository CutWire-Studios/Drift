#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariant>

#include "app/qmldata/KeyValueEntry.h"
#include "core/base/Expected.h"

namespace drift::market {
class Call;
class MarketTransport;
} // namespace drift::market

// The gadgets below are the manifest as QML reads it (MarketplaceManifestDto and the layout schema,
// docs/marketplace-layout.schema.json in CutWire-Studio). Absent keys read as empty values.

struct MarketQuota
{
    Q_GADGET
    Q_PROPERTY(int limit MEMBER limit FINAL)
    Q_PROPERTY(QString window MEMBER window FINAL)
    Q_PROPERTY(bool hasRemaining MEMBER hasRemaining FINAL)
    Q_PROPERTY(int remaining MEMBER remaining FINAL)
public:
    int limit = 0;
    QString window;
    // The server strips `remaining` in the manifest and leaves it null on a fan-out.
    bool hasRemaining = false;
    int remaining = 0;
    bool operator==(const MarketQuota &) const = default;

    static MarketQuota fromJson(const QJsonObject &object);
};

struct MarketFilterOption
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
public:
    QString id;
    QString label;
    bool operator==(const MarketFilterOption &) const = default;
};

// A stock provider's search filter. kind: toggle | text | enum (options).
struct MarketFilter
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QList<MarketFilterOption> options MEMBER options FINAL)
public:
    QString id;
    QString label;
    QString kind;
    QList<MarketFilterOption> options;
    bool operator==(const MarketFilter &) const = default;
};

struct MarketProvider
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QStringList capabilities MEMBER capabilities FINAL)
    Q_PROPERTY(QList<MarketFilter> filters MEMBER filters FINAL)
    Q_PROPERTY(MarketQuota quota MEMBER quota FINAL)
public:
    QString id;
    QString label;
    QStringList capabilities;
    QList<MarketFilter> filters;
    MarketQuota quota;
    bool operator==(const MarketProvider &) const = default;
};

// A subcategory (an sfx group's sounds); ids are either `sub` or `cat/sub`.
struct MarketSubcategory
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString mediaKind MEMBER mediaKind FINAL)
public:
    QString id;
    QString label;
    QString mediaKind;
    bool operator==(const MarketSubcategory &) const = default;
};

// Categories nest one level (the server's sfx index); deeper children are not shown anywhere.
struct MarketCategory
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString mediaKind MEMBER mediaKind FINAL)
    Q_PROPERTY(QList<MarketSubcategory> children MEMBER children FINAL)
public:
    QString id;
    QString label;
    QString mediaKind;
    QList<MarketSubcategory> children;
    bool operator==(const MarketCategory &) const = default;
};

// One source of the manifest. Empty id: no such source.
struct MarketSource
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString mediaKind MEMBER mediaKind FINAL)
    Q_PROPERTY(bool searchable MEMBER searchable FINAL)
    Q_PROPERTY(bool canResolve MEMBER canResolve FINAL)
    Q_PROPERTY(QList<MarketCategory> categories MEMBER categories FINAL)
    Q_PROPERTY(QList<MarketProvider> providers MEMBER providers FINAL)
    Q_PROPERTY(QStringList sorts MEMBER sorts FINAL)
public:
    QString id;
    QString kind;
    QString label;
    QString mediaKind;
    bool searchable = false;
    bool canResolve = false;
    QList<MarketCategory> categories;
    QList<MarketProvider> providers;
    QStringList sorts;
    bool operator==(const MarketSource &) const = default;
};

// What a section lists: a source id plus the query it starts from. Empty id: not source-bound.
struct MarketSourceBinding
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString category MEMBER category FINAL)
    Q_PROPERTY(QString q MEMBER q FINAL)
    Q_PROPERTY(QString sort MEMBER sort FINAL)
    Q_PROPERTY(QString period MEMBER period FINAL)
    Q_PROPERTY(QString provider MEMBER provider FINAL)
    Q_PROPERTY(QList<drift::KeyValueEntry> filters MEMBER filters FINAL)
public:
    QString id;
    QString category;
    QString q;
    QString sort;
    QString period;
    QString provider;
    QList<drift::KeyValueEntry> filters;
    bool operator==(const MarketSourceBinding &) const = default;
};

// A section action or a "See all" link. type: open-page (page) | open-item (source, id) |
// open-url (url); a See all link has only a page. Empty type and page: none.
struct MarketAction
{
    Q_GADGET
    Q_PROPERTY(QString type MEMBER type FINAL)
    Q_PROPERTY(QString page MEMBER page FINAL)
    Q_PROPERTY(QString source MEMBER source FINAL)
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString url MEMBER url FINAL)
public:
    QString type;
    QString page;
    QString source;
    QString id;
    QString url;
    bool operator==(const MarketAction &) const = default;
};

// One section of a page, the union of every section type's keys. limit is 0 when not given.
struct MarketSection
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString type MEMBER type FINAL)
    Q_PROPERTY(QString title MEMBER title FINAL)
    Q_PROPERTY(QString subtitle MEMBER subtitle FINAL)
    Q_PROPERTY(QString image MEMBER image FINAL)
    Q_PROPERTY(QString text MEMBER text FINAL)
    Q_PROPERTY(QString tone MEMBER tone FINAL)
    Q_PROPERTY(int limit MEMBER limit FINAL)
    Q_PROPERTY(bool searchable MEMBER searchable FINAL)
    Q_PROPERTY(QString target MEMBER target FINAL)
    Q_PROPERTY(MarketSourceBinding source MEMBER source FINAL)
    Q_PROPERTY(MarketAction action MEMBER action FINAL)
    Q_PROPERTY(MarketAction seeAll MEMBER seeAll FINAL)
public:
    QString id;
    QString type;
    QString title;
    QString subtitle;
    QString image;
    QString text;
    QString tone;
    int limit = 0;
    bool searchable = false;
    QString target;
    MarketSourceBinding source;
    MarketAction action;
    MarketAction seeAll;
    bool operator==(const MarketSection &) const = default;
};

// One page of the layout. Empty id: no such page.
struct MarketPage
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString title MEMBER title FINAL)
    Q_PROPERTY(QString icon MEMBER icon FINAL)
    Q_PROPERTY(QList<MarketSection> sections MEMBER sections FINAL)
public:
    QString id;
    QString title;
    QString icon;
    QList<MarketSection> sections;
    bool operator==(const MarketPage &) const = default;
};

// What a manifest document holds once pruned. `featuresJson` and `sourcesJson` are the `features`
// and `sources` objects as the server sent them, for MCP. Empty pages: the document is unusable.
struct MarketLayout
{
    QList<MarketPage> pages;
    QList<drift::KeyValueEntry> features;
    QList<MarketSource> sources;
    QJsonObject featuresJson;
    QJsonObject sourcesJson;
};

// The server-driven marketplace layout: which pages and sections exist and which sources they
// read. Loaded from the disk cache, else the bundled default, then refreshed from
// GET /marketplace with If-None-Match. Everything the UI shows comes out of prune(), so an
// unknown section type or a missing source never reaches a renderer.
class MarketplaceManifest : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QList<MarketPage> pages READ pages NOTIFY changed FINAL)
    Q_PROPERTY(QList<drift::KeyValueEntry> features READ features NOTIFY changed FINAL)
    Q_PROPERTY(QList<MarketSource> sources READ sources NOTIFY changed FINAL)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)
    Q_PROPERTY(bool offline READ offline NOTIFY errorChanged FINAL)
    Q_PROPERTY(int revision READ revision NOTIFY changed FINAL)

public:
    static constexpr int kSupportedSchema = 1;

    explicit MarketplaceManifest(QObject *parent = nullptr,
                                 drift::market::MarketTransport *transport = nullptr,
                                 const QString &cacheDir = {});

    QList<MarketPage> pages() const { return m_pages; }
    QList<drift::KeyValueEntry> features() const { return m_features; }
    QList<MarketSource> sources() const { return m_sources; }
    // The pruned `features` and `sources` objects as the server sent them, for MCP.
    QJsonObject featuresJson() const { return m_featuresJson; }
    QJsonObject sourcesJson() const { return m_sourcesJson; }
    bool loading() const { return m_loading; }
    QString error() const { return m_error; }
    bool offline() const { return m_offline; }
    int revision() const { return m_revision; }

    Q_INVOKABLE void refresh();
    // Empty id when there is no such source or page.
    Q_INVOKABLE MarketSource source(const QString &id) const;
    // Kept as QVariant: a flag's value is whatever JSON the server set for it.
    Q_INVOKABLE QVariant feature(const QString &key, const QVariant &fallback = {}) const;
    Q_INVOKABLE MarketPage page(const QString &id) const;
    Q_INVOKABLE void requestOpen(const QString &page, const QString &tab = {},
                                 const QString &source = {}, const QString &itemId = {});

    // Reads a manifest document and drops what this client cannot render. Empty pages in the result
    // mean the document is unusable (a schema other than this client's, or nothing left to show);
    // an error means the text is not a manifest at all.
    static Expected<MarketLayout> parse(QByteArrayView json, const QString &language = {});
    static QString uiLanguage();

signals:
    void changed();
    void loadingChanged();
    void errorChanged();
    void openRequested(const QString &page, const QString &tab, const QString &source,
                       const QString &itemId);

private:
    QString cachePath() const;
    QString etagPath() const;
    bool applyRaw(const QByteArray &raw);
    void loadLocal();
    void writeCache(const QByteArray &body, const QByteArray &etag) const;
    void setLoading(bool loading);
    void setStatus(const QString &error, bool offline);

    drift::market::MarketTransport *m_transport = nullptr;
    QString m_cacheDir;
    QByteArray m_raw;
    QByteArray m_etag;
    QList<MarketPage> m_pages;
    QList<drift::KeyValueEntry> m_features;
    QList<MarketSource> m_sources;
    QJsonObject m_featuresJson;
    QJsonObject m_sourcesJson;
    bool m_loading = false;
    QString m_error;
    bool m_offline = false;
    int m_revision = 0;
    QPointer<drift::market::Call> m_call;
};
