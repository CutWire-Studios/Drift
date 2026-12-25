#include "engine/capture/CaptureDevices.h"

#include "engine/capture/CameraInput.h"

#include <QAudioDevice>
#include <QCoreApplication>
#include <QMediaDevices>

#include <algorithm>

#if !defined(Q_OS_WASM)
extern "C" {
#include <libavdevice/avdevice.h>
#include <libavformat/avformat.h>
}
#endif

#if defined(Q_OS_ANDROID)
#include <camera/NdkCameraManager.h>
#include <camera/NdkCameraMetadata.h>
#elif defined(Q_OS_LINUX)
#include <fcntl.h>
#include <linux/videodev2.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace drift {

namespace {

// A device that hears the machine's own output rather than a microphone, recognised by the name
// the sound server gives it. Matching on the name avoids a platform #ifdef, and is all that can be
// done: nothing in the device API says "this is a loopback".
bool looksLikeLoopback(const QAudioDevice &device)
{
    const QString description = device.description().toLower();
    const QString id = QString::fromUtf8(device.id()).toLower();
    for (const QLatin1String token : {QLatin1String("monitor"), QLatin1String("loopback")}) {
        if (description.contains(token) || id.contains(token))
            return true;
    }
    return false;
}

#if !defined(Q_OS_WASM)
void registerDevices()
{
    static const bool registered = [] {
        avdevice_register_all();
        return true;
    }();
    Q_UNUSED(registered);
}
#endif

#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
// v4l2's device list is every /dev/video* node, and a UVC camera publishes a second node that
// carries only metadata. Listed, it would show every camera twice, once as a choice that cannot
// open. Memory-to-memory codec nodes (a Raspberry Pi has several) are not cameras either.
bool capturesVideo(const char *path)
{
    const int fd = ::open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return false;
    v4l2_capability cap{};
    const bool queried = ::ioctl(fd, VIDIOC_QUERYCAP, &cap) == 0;
    ::close(fd);
    if (!queried)
        return false;
    const __u32 caps =
        (cap.capabilities & V4L2_CAP_DEVICE_CAPS) ? cap.device_caps : cap.capabilities;
    if (caps & (V4L2_CAP_VIDEO_M2M | V4L2_CAP_VIDEO_M2M_MPLANE))
        return false;
    return (caps & (V4L2_CAP_VIDEO_CAPTURE | V4L2_CAP_VIDEO_CAPTURE_MPLANE)) != 0;
}
#endif

#if (defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)) || defined(Q_OS_WIN)
QList<CameraDevice> listedCameras()
{
    registerDevices();
    QList<CameraDevice> out;
#if defined(Q_OS_WIN)
    const AVInputFormat *input = av_find_input_format("dshow");
#else
    const AVInputFormat *input = av_find_input_format("v4l2");
#endif
    // An FFmpeg built without the input device is a machine without cameras, not an error.
    if (!input)
        return out;
    AVDeviceInfoList *list = nullptr;
    if (avdevice_list_input_sources(input, nullptr, nullptr, &list) < 0 || !list)
        return out;

    int defaultIndex = -1;
    for (int i = 0; i < list->nb_devices; ++i) {
        const AVDeviceInfo *device = list->devices[i];
#if defined(Q_OS_WIN)
        // dshow lists microphones alongside the cameras.
        const bool video =
            std::find(device->media_types, device->media_types + device->nb_media_types,
                      AVMEDIA_TYPE_VIDEO)
            != device->media_types + device->nb_media_types;
#else
        const bool video = capturesVideo(device->device_name);
#endif
        if (!video)
            continue;
        if (i == list->default_device)
            defaultIndex = int(out.size());
        out.append(CameraDevice{
            .id = QString::fromUtf8(device->device_name),
            .description = QString::fromUtf8(device->device_description),
        });
    }
    avdevice_free_list_devices(&list);

#if !defined(Q_OS_WIN)
    // v4l2 lists in directory order. By length first, so /dev/video10 comes after /dev/video2.
    if (defaultIndex < 0) {
        std::sort(out.begin(), out.end(), [](const CameraDevice &a, const CameraDevice &b) {
            return a.id.size() != b.id.size() ? a.id.size() < b.id.size() : a.id < b.id;
        });
    }
#endif
    if (!out.isEmpty())
        out[defaultIndex >= 0 ? defaultIndex : 0].isDefault = true;
    return out;
}
#endif

#if defined(Q_OS_ANDROID)
struct AndroidCamera
{
    QString id;
    uint8_t facing = ACAMERA_LENS_FACING_EXTERNAL;
    int32_t orientation = 0;
};

// In ACameraManager_getCameraIdList's order, which is also the order android_camera's
// camera_index counts in: it calls the same function and indexes the result.
QList<AndroidCamera> androidCameras()
{
    QList<AndroidCamera> out;
    ACameraManager *manager = ACameraManager_create();
    if (!manager)
        return out;
    ACameraIdList *ids = nullptr;
    if (ACameraManager_getCameraIdList(manager, &ids) == ACAMERA_OK && ids) {
        for (int i = 0; i < ids->numCameras; ++i) {
            AndroidCamera camera;
            camera.id = QString::fromUtf8(ids->cameraIds[i]);
            ACameraMetadata *metadata = nullptr;
            if (ACameraManager_getCameraCharacteristics(manager, ids->cameraIds[i], &metadata)
                    == ACAMERA_OK
                && metadata) {
                ACameraMetadata_const_entry entry{};
                if (ACameraMetadata_getConstEntry(metadata, ACAMERA_LENS_FACING, &entry)
                        == ACAMERA_OK
                    && entry.count > 0)
                    camera.facing = entry.data.u8[0];
                if (ACameraMetadata_getConstEntry(metadata, ACAMERA_SENSOR_ORIENTATION, &entry)
                        == ACAMERA_OK
                    && entry.count > 0)
                    camera.orientation = entry.data.i32[0];
                ACameraMetadata_free(metadata);
            }
            out.append(camera);
        }
        ACameraManager_deleteCameraIdList(ids);
    }
    ACameraManager_delete(manager);
    return out;
}

QString facingDescription(uint8_t facing)
{
    switch (facing) {
    case ACAMERA_LENS_FACING_FRONT:
        return QCoreApplication::translate("CaptureDevices", "Front camera");
    case ACAMERA_LENS_FACING_BACK:
        return QCoreApplication::translate("CaptureDevices", "Back camera");
    default:
        return QCoreApplication::translate("CaptureDevices", "External camera");
    }
}
#endif

} // namespace

QList<CameraDevice> CaptureDevices::cameras()
{
#if defined(Q_OS_ANDROID)
    QList<CameraDevice> out;
    const QList<AndroidCamera> cameras = androidCameras();
    for (const AndroidCamera &camera : cameras) {
        QString description = facingDescription(camera.facing);
        // A phone with several back cameras would otherwise list identical names.
        const auto same = std::count_if(cameras.begin(), cameras.end(),
                                        [&](const AndroidCamera &c) {
                                            return c.facing == camera.facing;
                                        });
        if (same > 1)
            description = QStringLiteral("%1 (%2)").arg(description, camera.id);
        out.append(CameraDevice{
            .id = camera.id,
            .description = description,
            .isDefault = out.isEmpty(),
        });
    }
    return out;
#elif defined(Q_OS_MACOS)
    return macCameras();
#elif defined(Q_OS_LINUX) || defined(Q_OS_WIN)
    return listedCameras();
#else
    return {};
#endif
}

std::optional<CameraInput> cameraInput(const QString &id, int fps)
{
#if defined(Q_OS_WASM)
    Q_UNUSED(id);
    Q_UNUSED(fps);
    return std::nullopt;
#else
    registerDevices();
#if defined(Q_OS_MACOS)
    return macCameraInput(id, fps);
#elif defined(Q_OS_ANDROID)
    const QList<AndroidCamera> cameras = androidCameras();
    if (cameras.isEmpty())
        return std::nullopt;
    qsizetype index = 0;
    for (qsizetype i = 0; i < cameras.size(); ++i) {
        if (cameras[i].id == id)
            index = i;
    }
    return CameraInput{
        .format = "android_camera",
        .url = cameras[index].id.toUtf8(),
        .options = {{"camera_index", QByteArray::number(index)},
                    {"framerate", QByteArray::number(fps)}},
        .rotation = cameras[index].orientation,
    };
#elif defined(Q_OS_LINUX) || defined(Q_OS_WIN)
    const QList<CameraDevice> cameras = listedCameras();
    if (cameras.isEmpty())
        return std::nullopt;
    auto it = std::find_if(cameras.begin(), cameras.end(),
                           [&](const CameraDevice &c) { return !id.isEmpty() && c.id == id; });
    if (it == cameras.end())
        it = std::find_if(cameras.begin(), cameras.end(),
                          [](const CameraDevice &c) { return c.isDefault; });
#if defined(Q_OS_WIN)
    Q_UNUSED(fps);
    // No framerate: dshow fails the open outright when the device has no mode at exactly the
    // requested rate, where v4l2 lets the driver round to the nearest one it has.
    return CameraInput{.format = "dshow", .url = "video=" + it->id.toUtf8(), .options = {}};
#else
    return CameraInput{.format = "v4l2",
                       .url = it->id.toUtf8(),
                       .options = {{"framerate", QByteArray::number(fps)}}};
#endif
#else
    Q_UNUSED(id);
    Q_UNUSED(fps);
    return std::nullopt;
#endif
#endif
}

QList<AudioInputDevice> CaptureDevices::audioInputs()
{
    QList<AudioInputDevice> out;
    const QAudioDevice fallback = QMediaDevices::defaultAudioInput();
    const QList<QAudioDevice> devices = QMediaDevices::audioInputs();
    for (const QAudioDevice &device : devices) {
        out.append(AudioInputDevice{
            .id = QString::fromUtf8(device.id()),
            .description = device.description(),
            .isDefault = device == fallback,
            .loopback = looksLikeLoopback(device),
        });
    }
    return out;
}

QString CaptureDevices::firstLoopbackInput()
{
    const QList<QAudioDevice> devices = QMediaDevices::audioInputs();
    for (const QAudioDevice &device : devices) {
        if (looksLikeLoopback(device))
            return QString::fromUtf8(device.id());
    }
    return {};
}

} // namespace drift
