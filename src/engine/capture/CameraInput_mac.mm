#include "engine/capture/CameraInput.h"

#import <AVFoundation/AVFoundation.h>

#include <algorithm>

namespace drift {

namespace {

// The device types FFmpeg's avfoundation asks for at Drift's deployment target, in the same
// order, so a position in this list is a position in avfoundation's.
NSArray<AVCaptureDevice *> *videoDevices()
{
    NSArray<AVCaptureDeviceType> *types = @[
        AVCaptureDeviceTypeBuiltInWideAngleCamera,
        AVCaptureDeviceTypeExternalUnknown,
    ];
    return [AVCaptureDeviceDiscoverySession
               discoverySessionWithDeviceTypes:types
                                     mediaType:AVMediaTypeVideo
                                      position:AVCaptureDevicePositionUnspecified]
        .devices;
}

// avfoundation fails the open unless some format's maximum frame rate is within 0.01 of the one
// asked for, and its default (29.97) is one many cameras do not have. So ask for a rate the device
// does have: the highest at or below `fps`, else the lowest above it.
double supportedFrameRate(AVCaptureDevice *device, int fps)
{
    double below = 0.0;
    double above = 0.0;
    for (AVCaptureDeviceFormat *format in device.formats) {
        for (AVFrameRateRange *range in format.videoSupportedFrameRateRanges) {
            const double rate = range.maxFrameRate;
            if (rate <= fps + 0.01)
                below = std::max(below, rate);
            else if (above == 0.0 || rate < above)
                above = rate;
        }
    }
    return below > 0.0 ? below : above;
}

} // namespace

QList<CameraDevice> macCameras()
{
    QList<CameraDevice> out;
    @autoreleasepool {
        NSString *fallback =
            [AVCaptureDevice defaultDeviceWithMediaType:AVMediaTypeVideo].uniqueID;
        for (AVCaptureDevice *device in videoDevices()) {
            out.append(CameraDevice{
                .id = QString::fromNSString(device.uniqueID),
                .description = QString::fromNSString(device.localizedName),
                .isDefault = fallback && [device.uniqueID isEqualToString:fallback],
            });
        }
        if (!out.isEmpty()
            && std::none_of(out.begin(), out.end(), [](const CameraDevice &c) { return c.isDefault; }))
            out.first().isDefault = true;
    }
    return out;
}

std::optional<CameraInput> macCameraInput(const QString &id, int fps)
{
    @autoreleasepool {
        NSArray<AVCaptureDevice *> *devices = videoDevices();
        if (devices.count == 0)
            return std::nullopt;

        NSUInteger index = NSNotFound;
        if (!id.isEmpty()) {
            NSString *wanted = id.toNSString();
            index = [devices indexOfObjectPassingTest:^BOOL(AVCaptureDevice *d, NSUInteger, BOOL *) {
                return [d.uniqueID isEqualToString:wanted];
            }];
        }
        if (index == NSNotFound) {
            NSString *fallback =
                [AVCaptureDevice defaultDeviceWithMediaType:AVMediaTypeVideo].uniqueID;
            index = [devices indexOfObjectPassingTest:^BOOL(AVCaptureDevice *d, NSUInteger, BOOL *) {
                return fallback && [d.uniqueID isEqualToString:fallback];
            }];
        }
        if (index == NSNotFound)
            index = 0;
        AVCaptureDevice *device = devices[index];

        // By name rather than index: avfoundation runs its own discovery session, and a Homebrew
        // FFmpeg built for a newer macOS asks for more device types, so positions can differ.
        // The name is matched as a prefix and split at ':', and one starting with a digit is
        // parsed as an index instead, so those few fall back to the position.
        const QString name = QString::fromNSString(device.localizedName);
        const QString trimmed = name.trimmed();
        const bool nameUsable =
            !trimmed.isEmpty() && !trimmed.front().isDigit() && !name.contains(QLatin1Char(':'));

        CameraInput input;
        input.format = "avfoundation";
        input.url = nameUsable ? name.toUtf8() : QByteArray::number(qulonglong(index));
        const double rate = supportedFrameRate(device, fps);
        if (rate > 0.0)
            input.options.append({"framerate", QByteArray::number(rate, 'f', 6)});
        return input;
    }
}

} // namespace drift
