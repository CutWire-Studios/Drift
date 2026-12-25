#pragma once

#include <QImage>
#include <QtGlobal>

#include <memory>

// One decoded picture handed from the decode thread to a PreviewVideoOutput. The decoder keeps a
// small pool of these and reuses one once nothing else holds it (use_count() == 1), so a frame is
// never rewritten while the scene graph may still be uploading it.
struct PreviewMediaFrame
{
    QImage image; // RGBX8888: opaque, in the layout the scene graph uploads without a conversion
    qint64 ptsUs = 0;
};

using PreviewMediaFramePtr = std::shared_ptr<const PreviewMediaFrame>;
