#pragma once

#include "app/editor/sessions/KeyframePointView.h"

#include <QString>
#include <QtCore/qobjectdefs.h>

// The payload of a Light clip for the inspector: type is "spot", "directional" or "point", color
// #rrggbb. Its position, target and rotation are the clip's ordinary keyframes.
struct ClipLightView
{
    Q_GADGET
    Q_PROPERTY(QString type MEMBER type FINAL)
    Q_PROPERTY(QString color MEMBER color FINAL)
    Q_PROPERTY(drift::KeyframeTrackView intensity MEMBER intensity FINAL)
    Q_PROPERTY(drift::KeyframeTrackView range MEMBER range FINAL)
    Q_PROPERTY(drift::KeyframeTrackView cone MEMBER cone FINAL)
    Q_PROPERTY(bool castsShadow MEMBER castsShadow FINAL)
    Q_PROPERTY(double shadowArea MEMBER shadowArea FINAL)
public:
    QString type;
    QString color;
    drift::KeyframeTrackView intensity;
    drift::KeyframeTrackView range;
    drift::KeyframeTrackView cone;
    bool castsShadow = true;
    double shadowArea = 0.0; // px; 0 = automatic
    bool operator==(const ClipLightView &) const = default;
};

// The payload of an Environment clip: rig is "even", "studio", "threePoint", "sunset" or
// "file", whose panorama is called fileName.
struct ClipEnvironmentView
{
    Q_GADGET
    Q_PROPERTY(QString rig MEMBER rig FINAL)
    Q_PROPERTY(QString fileName MEMBER fileName FINAL)
    Q_PROPERTY(drift::KeyframeTrackView intensity MEMBER intensity FINAL)
    Q_PROPERTY(drift::KeyframeTrackView rotation MEMBER rotation FINAL)
public:
    QString rig;
    QString fileName;
    drift::KeyframeTrackView intensity;
    drift::KeyframeTrackView rotation;
    bool operator==(const ClipEnvironmentView &) const = default;
};

// A clip under the playhead that a light can be aimed at.
struct LightAimTarget
{
    Q_GADGET
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(int clip MEMBER clip FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
public:
    int track = -1;
    int clip = -1;
    QString name;
    bool operator==(const LightAimTarget &) const = default;
};
