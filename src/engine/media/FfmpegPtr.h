#pragma once

#include <memory>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavfilter/avfilter.h>
#include <libavformat/avformat.h>
#include <libavutil/audio_fifo.h>
#include <libavutil/buffer.h>
#include <libavutil/frame.h>
#include <libavutil/mem.h>
#include <libavutil/tx.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

namespace drift {

// Owning handles for FFmpeg objects. The deleters accept null. Out-params that FFmpeg fills
// (avformat_open_input, swr_alloc_set_opts2, ...) take a local raw pointer that is then handed
// over with reset().

struct AvFrameDeleter
{
    void operator()(AVFrame *f) const { av_frame_free(&f); }
};
using AvFramePtr = std::unique_ptr<AVFrame, AvFrameDeleter>;

struct AvPacketDeleter
{
    void operator()(AVPacket *p) const { av_packet_free(&p); }
};
using AvPacketPtr = std::unique_ptr<AVPacket, AvPacketDeleter>;

struct AvCodecContextDeleter
{
    void operator()(AVCodecContext *c) const { avcodec_free_context(&c); }
};
using AvCodecContextPtr = std::unique_ptr<AVCodecContext, AvCodecContextDeleter>;

struct AvFormatInputDeleter
{
    void operator()(AVFormatContext *f) const { avformat_close_input(&f); }
};
using AvFormatInputPtr = std::unique_ptr<AVFormatContext, AvFormatInputDeleter>;

// A muxer context from avformat_alloc_output_context2. Closes the file unless the format has none.
struct AvFormatOutputDeleter
{
    void operator()(AVFormatContext *f) const
    {
        if (f->pb && !(f->oformat->flags & AVFMT_NOFILE))
            avio_closep(&f->pb);
        avformat_free_context(f);
    }
};
using AvFormatOutputPtr = std::unique_ptr<AVFormatContext, AvFormatOutputDeleter>;

struct SwsContextDeleter
{
    void operator()(SwsContext *s) const { sws_freeContext(s); }
};
using SwsContextPtr = std::unique_ptr<SwsContext, SwsContextDeleter>;

struct SwrContextDeleter
{
    void operator()(SwrContext *s) const { swr_free(&s); }
};
using SwrContextPtr = std::unique_ptr<SwrContext, SwrContextDeleter>;

struct AvFilterGraphDeleter
{
    void operator()(AVFilterGraph *g) const { avfilter_graph_free(&g); }
};
using AvFilterGraphPtr = std::unique_ptr<AVFilterGraph, AvFilterGraphDeleter>;

struct AvBufferRefDeleter
{
    void operator()(AVBufferRef *b) const { av_buffer_unref(&b); }
};
using AvBufferRefPtr = std::unique_ptr<AVBufferRef, AvBufferRefDeleter>;

struct AvAudioFifoDeleter
{
    void operator()(AVAudioFifo *f) const { av_audio_fifo_free(f); }
};
using AvAudioFifoPtr = std::unique_ptr<AVAudioFifo, AvAudioFifoDeleter>;

// Memory from av_malloc: FFT buffers want the alignment it gives.
struct AvFreeDeleter
{
    void operator()(void *p) const { av_free(p); }
};
template<typename T>
using AvMallocPtr = std::unique_ptr<T, AvFreeDeleter>;

struct AvTxContextDeleter
{
    void operator()(AVTXContext *t) const { av_tx_uninit(&t); }
};
using AvTxContextPtr = std::unique_ptr<AVTXContext, AvTxContextDeleter>;

} // namespace drift
