#pragma once

#include <QString>
#include <QtCore/qobjectdefs.h>

namespace drift {

// What dropping an asset (or a preset, or a generated item) on the timeline would do, and what
// dropAsset did. A refused drop has accepted false and a message; the other fields are the
// defaults. For an accepted drop, track and clip are set where the mode needs them, and the
// landing fields where the clip is placed at a time rather than on another clip.
struct AssetDropPlan
{
    Q_GADGET
    Q_PROPERTY(bool accepted MEMBER accepted FINAL)
    Q_PROPERTY(QString mode MEMBER mode FINAL)
    Q_PROPERTY(QString message MEMBER message FINAL)
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(int clip MEMBER clip FINAL)
    Q_PROPERTY(int newTrackIndex MEMBER newTrackIndex FINAL)
    Q_PROPERTY(double landingStart MEMBER landingStart FINAL)
    Q_PROPERTY(double landingDuration MEMBER landingDuration FINAL)
public:
    bool accepted = false;
    QString mode;
    QString message;
    int track = -1;
    int clip = -1;
    int newTrackIndex = -1;
    double landingStart = 0.0;
    double landingDuration = 0.0;
    bool operator==(const AssetDropPlan &) const = default;
};

// The project settings a media file suggests (AppController::suggestedProjectSetupForAsset).
struct AssetSetupSuggestion
{
    Q_GADGET
    Q_PROPERTY(int width MEMBER width FINAL)
    Q_PROPERTY(int height MEMBER height FINAL)
    Q_PROPERTY(double fps MEMBER fps FINAL)
    Q_PROPERTY(QString aspect MEMBER aspect FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
public:
    int width = 0;
    int height = 0;
    double fps = 0.0;
    QString aspect;
    QString name;
    QString kind;
    bool operator==(const AssetSetupSuggestion &) const = default;
};

} // namespace drift
