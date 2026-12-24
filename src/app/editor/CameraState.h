#pragma once

#include "app/editor/sessions/KeyframePointView.h"

#include <QList>
#include <QString>
#include <QtCore/qobjectdefs.h>

// The scene camera at a time, or `active` false when no camera clip covers it (the other fields
// then hold their defaults and must not be read).
struct CameraState
{
    Q_GADGET
    Q_PROPERTY(bool active MEMBER active FINAL)
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(int clip MEMBER clip FINAL)
    Q_PROPERTY(double start MEMBER start FINAL)
    Q_PROPERTY(double dur MEMBER dur FINAL)
    Q_PROPERTY(double x MEMBER x FINAL)
    Q_PROPERTY(double y MEMBER y FINAL)
    Q_PROPERTY(double z MEMBER z FINAL)
    Q_PROPERTY(double rotationX MEMBER rotationX FINAL)
    Q_PROPERTY(double rotationY MEMBER rotationY FINAL)
    Q_PROPERTY(double rotation MEMBER rotation FINAL)
    Q_PROPERTY(bool aim MEMBER aim FINAL)
    Q_PROPERTY(double poiX MEMBER poiX FINAL)
    Q_PROPERTY(double poiY MEMBER poiY FINAL)
    Q_PROPERTY(double poiZ MEMBER poiZ FINAL)
    Q_PROPERTY(double zoom MEMBER zoom FINAL)
    Q_PROPERTY(double focalLength MEMBER focalLength FINAL)
    Q_PROPERTY(double fov MEMBER fov FINAL)
    Q_PROPERTY(QList<double> eye MEMBER eye FINAL)
public:
    bool active = false;
    int track = -1;
    int clip = -1;
    double start = 0.0;
    double dur = 0.0;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double rotationX = 0.0;
    double rotationY = 0.0;
    double rotation = 0.0;
    bool aim = false;
    double poiX = 0.0;
    double poiY = 0.0;
    double poiZ = 0.0;
    double zoom = 0.0;
    double focalLength = 0.0;
    double fov = 0.0;
    QList<double> eye;
    bool operator==(const CameraState &) const = default;
};

struct CameraMovePreset
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
public:
    QString id;
    QString label;
    bool operator==(const CameraMovePreset &) const = default;
};

// The lens of a Camera clip for the inspector (Clip::lens): fogColor is #rrggbb, and an empty track
// means its default (core/project/sources/CameraLens.h).
struct ClipLensView
{
    Q_GADGET
    Q_PROPERTY(bool depthOfField MEMBER depthOfField FINAL)
    Q_PROPERTY(drift::KeyframeTrackView focusDistance MEMBER focusDistance FINAL)
    Q_PROPERTY(drift::KeyframeTrackView fStop MEMBER fStop FINAL)
    Q_PROPERTY(bool fog MEMBER fog FINAL)
    Q_PROPERTY(QString fogColor MEMBER fogColor FINAL)
    Q_PROPERTY(drift::KeyframeTrackView fogStart MEMBER fogStart FINAL)
    Q_PROPERTY(drift::KeyframeTrackView fogDensity MEMBER fogDensity FINAL)
public:
    bool depthOfField = false;
    drift::KeyframeTrackView focusDistance;
    drift::KeyframeTrackView fStop;
    bool fog = false;
    QString fogColor;
    drift::KeyframeTrackView fogStart;
    drift::KeyframeTrackView fogDensity;
    bool operator==(const ClipLensView &) const = default;
};
