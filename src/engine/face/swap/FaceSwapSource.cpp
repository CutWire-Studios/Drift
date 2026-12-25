#include "engine/face/swap/FaceSwapSource.h"

#include "engine/face/tracking/FaceLandmarker.h"
#include "engine/face/tracking/FaceTrack.h"

#include <QFile>
#include "engine/decode/probe/StillImage.h"


#include <algorithm>

namespace drift {

QImage loadFaceSwapPhoto(const QString &path)
{
    if (path.isEmpty())
        return {};

    // Phone photos are usually stored unrotated with an EXIF orientation tag; decodeStillImage
    // applies it. Without that the ingest and the renderer would still agree with each other,
    // but both would be sideways.
    QImage image = drift::decodeStillImage(path);
    if (image.isNull())
        return {};

    if (image.width() > kFaceSwapPhotoMaxEdge || image.height() > kFaceSwapPhotoMaxEdge) {
        image = image.scaled(kFaceSwapPhotoMaxEdge, kFaceSwapPhotoMaxEdge, Qt::KeepAspectRatio,
                             Qt::SmoothTransformation);
    }
    return image.convertToFormat(QImage::Format_RGBA8888);
}

Expected<> ingestFaceSwapSource(const QString &photoPath)
{
    const auto fail = [](const QString &message) { return std::unexpected(message); };

    const QString sidecar = faceSwapSourcePath(photoPath);
    if (sidecar.isEmpty())
        return fail(QStringLiteral("Could not open the face swap cache"));

    const QImage photo = loadFaceSwapPhoto(photoPath);
    if (photo.isNull())
        return fail(QStringLiteral("Could not read that image"));

    FaceLandmarker &landmarker = FaceLandmarker::instance();
    if (!landmarker.available())
        return fail(landmarker.lastError());

    const QList<FaceAnchors> faces = landmarker.detect(photo);
    const bool anyMesh = std::any_of(faces.cbegin(), faces.cend(), [](const FaceAnchors &a) {
        return a.valid && a.hasMesh;
    });
    if (!anyMesh)
        return fail(QStringLiteral("No face found in that photo"));

    // A still photo's landmarks are exactly a one-frame face track, so this reuses the track
    // writer rather than inventing a second sidecar format. fps is nominal: nothing samples it.
    FaceTrack track;
    track.fps = 1;
    track.startSrcUs = 0;
    track.frames.append(FaceTrackFrame{faces});

    if (const auto written = writeFaceTrack(sidecar, track); !written)
        return fail(written.error().isEmpty() ? QStringLiteral("Could not cache the photo's landmarks") : written.error());
    return {};
}

bool faceSwapSourceReady(const QString &photoPath)
{
    const QString sidecar = faceSwapSourcePath(photoPath);
    return !sidecar.isEmpty() && QFile::exists(sidecar);
}

} // namespace drift
