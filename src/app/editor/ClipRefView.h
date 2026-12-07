#pragma once

#include <QtCore/qobjectdefs.h>

// A {track, clip} reference to a clip, as the clip lists of the sequence-mask calls take them and
// the shape clip adders return them. -1 when there is no clip.
struct ClipRefView
{
    Q_GADGET
    Q_PROPERTY(int track MEMBER track FINAL)
    Q_PROPERTY(int clip MEMBER clip FINAL)

public:
    int track = -1;
    int clip = -1;
    bool operator==(const ClipRefView &) const = default;
};
