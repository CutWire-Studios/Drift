#include "app/online/marketplace/MarketInstallRouter.h"

#include "app/online/assets/DriftAssetStore.h"
#include "app/online/assets/SfxLibrary.h"
#include "app/online/downloads/DownloadCenter.h"
#include "app/online/marketplace/CommunityInstaller.h"
#include "app/online/marketplace/StockInstaller.h"

#include <QUrl>

MarketInstallRouter::MarketInstallRouter(StockInstaller *stock, DriftAssetStore *assets, SfxLibrary *sfx,
                                         CommunityInstaller *community, DownloadCenter *center,
                                         QObject *parent)
    : QObject(parent)
    , m_stock(stock)
    , m_assets(assets)
    , m_sfx(sfx)
    , m_community(community)
    , m_center(center)
{
    const auto fromJob = [this](const QString &id) {
        const DownloadCenter::Job job = m_center->job(id);
        if (job.kind != QLatin1String("stock"))
            return;
        const int slash = id.indexOf(QLatin1Char('/'));
        bump(id.left(slash), id.mid(slash + 1));
    };
    if (m_center) {
        connect(m_center, &DownloadCenter::jobStarted, this, fromJob);
        connect(m_center, &DownloadCenter::jobFinished, this, fromJob);
    }
    if (m_assets) {
        connect(m_assets, &DriftAssetStore::stateChanged, this, [this](const QString &key) {
            bump(QStringLiteral("drift-assets"), key.section(QStringLiteral("--"), 0, 0));
        });
    }
    if (m_sfx) {
        connect(m_sfx, &SfxLibrary::stateChanged, this,
                [this](const QString &id) { bump(QStringLiteral("sfx"), id); });
    }
    if (m_community)
        connect(m_community, &CommunityInstaller::stateChanged, this, &MarketInstallRouter::bump);
}

QString MarketInstallRouter::family(const QString &source)
{
    if (source.startsWith(QLatin1String("stock.")))
        return QStringLiteral("stock");
    if (source == QLatin1String("drift-assets") || source == QLatin1String("sfx"))
        return source;
    if (source.startsWith(QLatin1String("community.")))
        return QStringLiteral("community");
    return {};
}

void MarketInstallRouter::bump(const QString &source, const QString &itemId)
{
    ++m_revision;
    emit revisionChanged();
    emit stateChanged(source, itemId);
}

void MarketInstallRouter::install(const MarketItem &item, const QString &variantId, const QString &destDir)
{
    const QString kind = family(item.source);
    if (kind == QLatin1String("stock") && m_stock) {
        m_stock->download(item.source, item.id, variantId,
                          destDir.isEmpty() ? QUrl() : QUrl::fromLocalFile(destDir), item.title,
                          item.mediaKind);
    } else if (kind == QLatin1String("drift-assets") && m_assets) {
        m_assets->install(item, variantId);
    } else if (kind == QLatin1String("sfx") && m_sfx) {
        m_sfx->install(item);
    } else if (kind == QLatin1String("community") && m_community) {
        m_community->install(item);
    }
}

QString MarketInstallRouter::installState(const MarketItem &item, const QString &variantId) const
{
    const QString kind = family(item.source);
    if (kind == QLatin1String("stock") && m_center) {
        const DownloadCenter::Job job = m_center->job(StockInstaller::jobId(item.source, item.id));
        if (job.id.isEmpty() || job.status == QLatin1String("cancelled"))
            return QStringLiteral("none");
        if (job.status == QLatin1String("done"))
            return QStringLiteral("installed");
        return job.status == QLatin1String("failed") ? QStringLiteral("failed") : QStringLiteral("installing");
    }
    if (kind == QLatin1String("drift-assets") && m_assets)
        return m_assets->itemState(item, variantId);
    if (kind == QLatin1String("sfx") && m_sfx)
        return m_sfx->state(item.id);
    if (kind == QLatin1String("community") && m_community)
        return m_community->state(item);
    return QStringLiteral("none");
}

MarketInstallResult MarketInstallRouter::installResult(const MarketItem &item, const QString &variantId) const
{
    const QString kind = family(item.source);
    if (kind == QLatin1String("community") && m_community)
        return m_community->result(item);
    MarketInstallResult out;
    if (kind == QLatin1String("stock") && m_center) {
        const QVariantMap result = m_center->job(StockInstaller::jobId(item.source, item.id)).result;
        out.path = result.value(QStringLiteral("path")).toString();
        out.assetId = result.value(QStringLiteral("assetId")).toString();
        out.destinationDir = result.value(QStringLiteral("destinationDir")).toString();
    } else if (kind == QLatin1String("drift-assets") && m_assets) {
        out.path = m_assets->localPath(m_assets->installKey(item, variantId));
    } else if (kind == QLatin1String("sfx") && m_sfx) {
        out.path = m_sfx->localPath(item.id);
    }
    return out;
}

QString MarketInstallRouter::installedPath(const MarketItem &item, const QString &variantId) const
{
    return installResult(item, variantId).path;
}

#include "moc_MarketInstallRouter.cpp"
