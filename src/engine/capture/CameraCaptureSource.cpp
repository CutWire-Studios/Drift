#include "engine/capture/CameraCaptureSource.h"

#include "engine/capture/CameraInput.h"
#include "engine/capture/CaptureDevices.h"
#include "engine/media/FfmpegPtr.h"

#include <QElapsedTimer>
#include <QMetaObject>
#include <QTransform>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>

extern "C" {
#include <libavutil/dict.h>
#include <libavutil/error.h>
}

namespace drift {

namespace {

// avfoundation never waits for a frame, and the other devices are opened non-blocking (see run()),
// so an empty read is retried after this long. Short, because a frame is timestamped when it is
// read.
constexpr auto kPollInterval = std::chrono::milliseconds(2);

int interruptRequested(void *opaque)
{
    return static_cast<const std::atomic<bool> *>(opaque)->load() ? 1 : 0;
}

QString errorText(int error)
{
    char buffer[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(error, buffer, sizeof(buffer));
    return QString::fromUtf8(buffer);
}

} // namespace

struct CameraCaptureSource::Impl
{
    std::thread worker;
    std::atomic<bool> stopRequested{false};
    std::mutex waitMutex;
    std::condition_variable wake;
    // Bumped on every start, so a frame or error still queued from an earlier run is dropped.
    quint64 session = 0;
    bool running = false;

    void finish();
    void run(CameraCaptureSource *q, quint64 runSession, const QString &cameraId, int fps);
};

void CameraCaptureSource::Impl::finish()
{
    {
        const std::lock_guard lock(waitMutex);
        stopRequested = true;
    }
    wake.notify_all();
    if (worker.joinable())
        worker.join();
}

void CameraCaptureSource::Impl::run(CameraCaptureSource *q, quint64 runSession,
                                    const QString &cameraId, int fps)
{
    // Everything the caller sees crosses to the source's thread, where a run that has since been
    // stopped is ignored.
    const auto post = [q, runSession](auto fn) {
        QMetaObject::invokeMethod(
            q,
            [q, runSession, fn] {
                if (q->d->running && q->d->session == runSession)
                    fn();
            },
            Qt::QueuedConnection);
    };
    const auto fail = [&](const QString &message) {
        if (!stopRequested)
            post([q, message] { emit q->failed(message); });
    };

    const std::optional<CameraInput> input = cameraInput(cameraId, fps);
    if (!input) {
        fail(CameraCaptureSource::tr("No camera is connected."));
        return;
    }
    const AVInputFormat *device = av_find_input_format(input->format.constData());
    AVFormatContext *raw = device ? avformat_alloc_context() : nullptr;
    if (!raw) {
        fail(CameraCaptureSource::tr("This build of Drift cannot record from a camera."));
        return;
    }
    // Non-blocking, because none of the four devices consults the interrupt callback while it
    // waits for a frame: a camera that stopped delivering would otherwise hold stop() forever.
    // The callback still covers the open.
    raw->flags |= AVFMT_FLAG_NONBLOCK;
    raw->interrupt_callback = AVIOInterruptCB{&interruptRequested, &stopRequested};
    AVDictionary *options = nullptr;
    for (const auto &[key, value] : input->options)
        av_dict_set(&options, key.constData(), value.constData(), 0);
    const int opened = avformat_open_input(&raw, input->url.constData(), device, &options);
    av_dict_free(&options);
    if (opened < 0) {
        fail(CameraCaptureSource::tr("Could not open the camera: %1").arg(errorText(opened)));
        return;
    }
    const AvFormatInputPtr format(raw);

    const int streamIndex =
        av_find_best_stream(format.get(), AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    const AVCodecParameters *parameters =
        streamIndex >= 0 ? format->streams[streamIndex]->codecpar : nullptr;
    const AVCodec *codec = parameters ? avcodec_find_decoder(parameters->codec_id) : nullptr;
    const AvCodecContextPtr decoder(codec ? avcodec_alloc_context3(codec) : nullptr);
    if (decoder) {
        // Frame threading holds frames back to fill its pipeline, which would make every
        // timestamp late by that many frames.
        decoder->thread_type = FF_THREAD_SLICE;
    }
    if (!decoder || avcodec_parameters_to_context(decoder.get(), parameters) < 0
        || avcodec_open2(decoder.get(), codec, nullptr) < 0) {
        fail(CameraCaptureSource::tr("Drift cannot decode this camera's video."));
        return;
    }

    const AvPacketPtr packet(av_packet_alloc());
    const AvFramePtr frame(av_frame_alloc());
    SwsContextPtr sws;
    int swsWidth = 0;
    int swsHeight = 0;
    int swsFormat = AV_PIX_FMT_NONE;
    bool swsFullRange = false;
    // 32-bit BGRA is what CaptureWriter converts from without another pass.
    QImage pooled;
    QElapsedTimer clock;
    bool announced = false;

    while (!stopRequested) {
        const int read = av_read_frame(format.get(), packet.get());
        if (read == AVERROR(EAGAIN)) {
            std::unique_lock lock(waitMutex);
            wake.wait_for(lock, kPollInterval, [this] { return stopRequested.load(); });
            continue;
        }
        if (read < 0) {
            fail(CameraCaptureSource::tr("The camera stopped working."));
            return;
        }
        const int sent = packet->stream_index == streamIndex
                             ? avcodec_send_packet(decoder.get(), packet.get())
                             : AVERROR(EINVAL);
        av_packet_unref(packet.get());
        // A USB camera drops the odd corrupt MJPEG frame; skipping it is all there is to do.
        if (sent < 0)
            continue;

        while (avcodec_receive_frame(decoder.get(), frame.get()) == 0) {
            const bool fullRange = frame->color_range == AVCOL_RANGE_JPEG;
            if (!sws || frame->width != swsWidth || frame->height != swsHeight
                || frame->format != swsFormat || fullRange != swsFullRange) {
                sws.reset(sws_getContext(frame->width, frame->height,
                                         AVPixelFormat(frame->format), frame->width,
                                         frame->height, AV_PIX_FMT_BGRA, SWS_BILINEAR, nullptr,
                                         nullptr, nullptr));
                if (!sws) {
                    fail(CameraCaptureSource::tr("Drift cannot decode this camera's video."));
                    return;
                }
                // MJPEG decodes to full-range YUV, which swscale only knows from the YUVJ formats,
                // not from the frame's colour range: without this a camera that decodes to plain
                // YUV with a full range records washed out.
                int *inverse = nullptr;
                int *table = nullptr;
                int srcRange = 0;
                int dstRange = 0;
                int brightness = 0;
                int contrast = 0;
                int saturation = 0;
                if (fullRange
                    && sws_getColorspaceDetails(sws.get(), &inverse, &srcRange, &table, &dstRange,
                                                &brightness, &contrast, &saturation)
                           >= 0) {
                    sws_setColorspaceDetails(sws.get(), inverse, 1, table, dstRange, brightness,
                                             contrast, saturation);
                }
                swsWidth = frame->width;
                swsHeight = frame->height;
                swsFormat = frame->format;
                swsFullRange = fullRange;
            }

            const QSize size(frame->width, frame->height);
            // Reused once the receiving thread has dropped its copy of the previous frame, so a
            // steady recording allocates nothing. The fence pairs with the release in that
            // reference drop: the reader's last reads happen before these writes.
            if (!pooled.isDetached() || pooled.size() != size)
                pooled = QImage(size, QImage::Format_ARGB32);
            std::atomic_thread_fence(std::memory_order_acquire);
            uint8_t *const planes[1] = {pooled.bits()};
            const int strides[1] = {int(pooled.bytesPerLine())};
            sws_scale(sws.get(), frame->data, frame->linesize, 0, frame->height, planes, strides);

            const QImage image = input->rotation % 360 == 0
                                     ? pooled
                                     : pooled.transformed(QTransform().rotate(input->rotation));

            // The first frame is what tells the caller the real size, and defines zero: a camera's
            // own frame times are not comparable with the screen's.
            if (!announced) {
                announced = true;
                clock.start();
                post([q, imageSize = image.size()] { emit q->started(imageSize); });
            }
            const TimeUs timestamp = TimeUs(clock.nsecsElapsed() / 1000);
            post([q, image, timestamp] { emit q->frame(image, timestamp); });
        }
    }
}

CameraCaptureSource::CameraCaptureSource(QObject *parent)
    : ScreenCaptureSource(parent)
    , d(std::make_unique<Impl>())
{
}

CameraCaptureSource::~CameraCaptureSource()
{
    // The worker posts to this object, so it has to be gone before the object is.
    d->finish();
}

ScreenCaptureSource::Capabilities CameraCaptureSource::capabilities() const
{
    Capabilities caps;
    // A camera is neither a screen nor a window, and there is no picker to defer to: the caller
    // chooses the device from CaptureDevices::cameras().
    caps.screens = false;
    caps.windows = false;
    caps.platformChoosesSource = false;
    caps.cursorOptional = false;
    return caps;
}

bool CameraCaptureSource::active() const
{
    return d->running;
}

void CameraCaptureSource::start(const CaptureRequest &request)
{
    if (d->running) {
        emit failed(tr("A camera recording is already running."));
        return;
    }

    d->stopRequested = false;
    d->running = true;
    const quint64 session = ++d->session;
    d->worker = std::thread([this, session, cameraId = request.cameraId, fps = request.fps] {
        d->run(this, session, cameraId, fps);
    });
}

void CameraCaptureSource::stop()
{
    if (!d->running)
        return;
    d->running = false;
    d->finish();
    emit stopped();
}

} // namespace drift
