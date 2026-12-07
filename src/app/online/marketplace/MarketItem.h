#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QtCore/qobjectdefs.h>

// A listing's licence (StockLicenseDto). Empty name: no licence to show.
struct MarketLicense
{
    Q_GADGET
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString url MEMBER url FINAL)
    Q_PROPERTY(QString attribution MEMBER attribution FINAL)
public:
    QString name;
    QString url;
    QString attribution;
    bool operator==(const MarketLicense &) const = default;
};

// One installable variant of a listing: a stock resolution or a Drift Assets design.
struct MarketVariant
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(int width MEMBER width FINAL)
    Q_PROPERTY(int height MEMBER height FINAL)
    Q_PROPERTY(QString mime MEMBER mime FINAL)
    Q_PROPERTY(double size MEMBER size FINAL)
public:
    QString id;
    QString label;
    int width = 0;
    int height = 0;
    QString mime;
    double size = 0;
    bool operator==(const MarketVariant &) const = default;
};

// The source-specific `extra` of a listing, as the union of what each source sends: Drift Assets
// (kind, categoryLabel, slots), SFX (peaks), stock (provider, downloadable, creator) and community
// (version, minAppVersion). `downloadable` is true unless the source says otherwise.
struct MarketItemExtra
{
    Q_GADGET
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QString categoryLabel MEMBER categoryLabel FINAL)
    Q_PROPERTY(int slotCount MEMBER slotCount FINAL)
    Q_PROPERTY(QString peaks MEMBER peaks FINAL)
    Q_PROPERTY(QString provider MEMBER provider FINAL)
    Q_PROPERTY(bool downloadable MEMBER downloadable FINAL)
    Q_PROPERTY(QString creator MEMBER creator FINAL)
    Q_PROPERTY(QString version MEMBER version FINAL)
    Q_PROPERTY(QString minAppVersion MEMBER minAppVersion FINAL)
public:
    QString kind;
    QString categoryLabel;
    int slotCount = 0;
    QString peaks;
    QString provider;
    bool downloadable = true;
    QString creator;
    QString version;
    QString minAppVersion;
    bool operator==(const MarketItemExtra &) const = default;
};

// One marketplace listing (MarketItemDto) from any source. Empty id: no item. `json` is C++ only:
// the listing as the server sent it, which MCP passes through for the open-ended parts (licence,
// extra, description) so its replies stay exactly what the server said.
struct MarketItem
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString source MEMBER source FINAL)
    Q_PROPERTY(QString title MEMBER title FINAL)
    Q_PROPERTY(QString subtitle MEMBER subtitle FINAL)
    Q_PROPERTY(QString description MEMBER description FINAL)
    Q_PROPERTY(QString thumbUrl MEMBER thumbUrl FINAL)
    Q_PROPERTY(QString previewUrl MEMBER previewUrl FINAL)
    Q_PROPERTY(QString mediaKind MEMBER mediaKind FINAL)
    Q_PROPERTY(double durationMs MEMBER durationMs FINAL)
    Q_PROPERTY(int width MEMBER width FINAL)
    Q_PROPERTY(int height MEMBER height FINAL)
    Q_PROPERTY(QStringList tags MEMBER tags FINAL)
    Q_PROPERTY(MarketLicense license MEMBER license FINAL)
    Q_PROPERTY(QList<MarketVariant> variants MEMBER variants FINAL)
    Q_PROPERTY(QString webUrl MEMBER webUrl FINAL)
    Q_PROPERTY(QString category MEMBER category FINAL)
    Q_PROPERTY(QString minAppVersion MEMBER minAppVersion FINAL)
    Q_PROPERTY(MarketItemExtra extra MEMBER extra FINAL)
public:
    QString id;
    QString source;
    QString title;
    QString subtitle;
    QString description;
    QString thumbUrl;
    QString previewUrl;
    QString mediaKind;
    double durationMs = 0;
    int width = 0;
    int height = 0;
    QStringList tags;
    MarketLicense license;
    QList<MarketVariant> variants;
    QString webUrl;
    QString category;
    QString minAppVersion;
    MarketItemExtra extra;
    QJsonObject json;
    bool operator==(const MarketItem &) const = default;

    // Values are read through QVariant, the way the QVariantMap this replaces converted them, so a
    // number sent as a string still reads as a number.
    static MarketItem fromJson(const QJsonObject &object);
};

// What an install left behind: the file, the bin asset, and for a community add-on what it
// installed as (kind, itemId, id). Empty path and id: nothing recorded.
struct MarketInstallResult
{
    Q_GADGET
    Q_PROPERTY(QString path MEMBER path FINAL)
    Q_PROPERTY(QString assetId MEMBER assetId FINAL)
    Q_PROPERTY(QString destinationDir MEMBER destinationDir FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QString itemId MEMBER itemId FINAL)
    Q_PROPERTY(QString id MEMBER id FINAL)
public:
    QString path;
    QString assetId;
    QString destinationDir;
    QString kind;
    QString itemId;
    QString id;
    bool operator==(const MarketInstallResult &) const = default;
};
