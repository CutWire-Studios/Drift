#pragma once

#include <QRectF>
#include <QString>
#include <QtCore/qobjectdefs.h>

namespace drift {

// One bin asset as the bin, the timeline and the MCP code read it: the MediaAsset fields they show
// plus the values derived from them (placed length, effective rotation, favourite count) and the
// asset's index in the bin.
struct AssetView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QString duration MEMBER duration FINAL)
    Q_PROPERTY(double durationSeconds MEMBER durationSeconds FINAL)
    Q_PROPERTY(double placedDurationSeconds MEMBER placedDurationSeconds FINAL)
    Q_PROPERTY(QString path MEMBER path FINAL)
    Q_PROPERTY(QRectF sourceFrame MEMBER sourceFrame FINAL)
    Q_PROPERTY(int width MEMBER width FINAL)
    Q_PROPERTY(int height MEMBER height FINAL)
    Q_PROPERTY(double fps MEMBER fps FINAL)
    Q_PROPERTY(int sampleRate MEMBER sampleRate FINAL)
    Q_PROPERTY(int rotationDegrees MEMBER rotationDegrees FINAL)
    Q_PROPERTY(int rotationOverride MEMBER rotationOverride FINAL)
    Q_PROPERTY(int effectiveRotation MEMBER effectiveRotation FINAL)
    Q_PROPERTY(int rotationCorrection MEMBER rotationCorrection FINAL)
    Q_PROPERTY(double trimInSeconds MEMBER trimInSeconds FINAL)
    Q_PROPERTY(double trimOutSeconds MEMBER trimOutSeconds FINAL)
    Q_PROPERTY(QString thumbnailPath MEMBER thumbnailPath FINAL)
    Q_PROPERTY(QString filmstripPath MEMBER filmstripPath FINAL)
    Q_PROPERTY(int assetIndex MEMBER assetIndex FINAL)
    Q_PROPERTY(QString folderId MEMBER folderId FINAL)
    Q_PROPERTY(QString sequenceId MEMBER sequenceId FINAL)
    Q_PROPERTY(int rating MEMBER rating FINAL)
    Q_PROPERTY(QString maskRole MEMBER maskRole FINAL)
    Q_PROPERTY(int rangeCount MEMBER rangeCount FINAL)
    Q_PROPERTY(int favoriteRangeCount MEMBER favoriteRangeCount FINAL)
public:
    QString id;
    QString name;
    QString kind;
    QString duration;
    double durationSeconds = 0.0;
    double placedDurationSeconds = 0.0;
    QString path;
    QRectF sourceFrame;
    int width = 0;
    int height = 0;
    double fps = 0.0;
    int sampleRate = 0;
    int rotationDegrees = 0;
    int rotationOverride = 0;
    int effectiveRotation = 0;
    int rotationCorrection = 0;
    double trimInSeconds = 0.0;
    double trimOutSeconds = 0.0;
    QString thumbnailPath;
    QString filmstripPath;
    int assetIndex = 0;
    QString folderId;
    QString sequenceId;
    int rating = 0;
    QString maskRole;
    int rangeCount = 0;
    int favoriteRangeCount = 0;
    bool operator==(const AssetView &) const = default;
};

} // namespace drift
