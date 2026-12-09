#pragma once

#include "engine/media/FfmpegPtr.h"
#include "engine/repair/RepairTypes.h"

#include <QByteArray>
#include <QString>

#include <atomic>
#include <functional>
#include <vector>

namespace drift::repair {

class RepairFile;

// Whether libavcodec flagged the picture as broken, concealed or missing a reference.
bool frameLooksDamaged(const AVFrame *frame);

// Decodes pictures recovered by the carver: each access unit becomes one Annex B packet (start
// codes in place of the length prefixes, parameter sets in front of every keyframe), fed to a
// software libavcodec decoder.
class CarvedDecoder
{
public:
    CarvedDecoder(RepairFile &file, Codec codec, int lengthSize, QByteArray annexBParams);

    // `threads` 0 lets libavcodec pick.
    bool open(int threads = 0);
    bool isOpen() const { return bool(m_ctx); }
    // From the SPS timing info once a picture has been decoded; 0/1 when the stream has none.
    AVRational frameRate() const { return m_ctx ? m_ctx->framerate : AVRational{0, 1}; }

    struct Stats
    {
        int frames = 0;
        int damaged = 0;
        int sendErrors = 0;
    };

    // Called per decoded picture with its access unit index. Return false to stop.
    using FrameFn = std::function<bool(int unit, const AVFrame *frame, bool damaged)>;

    // Decodes units [first, last] in order, starting from the keyframe at or before `first` so
    // predicted pictures have their references. Partial units are fed as far as they go.
    Stats decodeRange(const std::vector<CarvedNal> &nals, const std::vector<AccessUnit> &units, int first,
                      int last, const FrameFn &onFrame, const std::atomic<bool> *cancel = nullptr);

    // Decodes each keyframe in [first, last] on its own.
    Stats decodeKeys(const std::vector<CarvedNal> &nals, const std::vector<AccessUnit> &units, int first,
                     int last, const FrameFn &onFrame, const std::atomic<bool> *cancel = nullptr);

    // The Annex B bytes of one unit (parameter sets first when it is a keyframe).
    QByteArray annexB(const std::vector<CarvedNal> &nals, const AccessUnit &unit);

private:
    bool send(const QByteArray &data, int unit, Stats &stats, const FrameFn &onFrame, bool &stop);
    bool receive(Stats &stats, const FrameFn &onFrame, bool &stop);

    RepairFile &m_file;
    Codec m_codec;
    int m_lengthSize;
    QByteArray m_params;
    AvCodecContextPtr m_ctx;
    AvPacketPtr m_packet;
    AvFramePtr m_frame;
};

} // namespace drift::repair
