#pragma once

#include "engine/repair/NalCarver.h"
#include "engine/repair/RepairTypes.h"

#include <QByteArray>
#include <QSize>
#include <QString>

#include <atomic>
#include <functional>

namespace drift::repair {

class RepairFile;

// What a healthy clip from the same camera tells us about a damaged one: cameras and phones
// write the same SPS/PPS for every recording made with the same settings.
struct ReferenceClip
{
    QString error; // translated; empty on success
    Codec codec = Codec::Unknown;
    QByteArray annexBParams;
    int lengthSize = 0; // NAL length prefix size from avcC / hvcC; 0 when the clip is Annex B
    int width = 0;
    int height = 0;
    int rotation = 0;
    double fps = 0;
};

ReferenceClip readReferenceClip(const QString &path);

// Settings an x264 encoder stamps into its user-data SEI ("cabac=1 ref=3 ... bframes=3 ...").
struct X264Options
{
    bool present = false;
    bool cabac = true;
    bool dct8x8 = true;
    int refs = 3;
    int bframes = 3;
    bool bPyramid = true;
    bool weightP = true;
    bool weightB = true;
    int chromaQpOffset = 0;
    int qp = -1; // initial QP hint (constant-QP or rounded CRF), -1 when unknown
};

X264Options parseX264Options(const QByteArray &text);

// One synthetic H.264 SPS + PPS pair as Annex B.
struct SpsGuess
{
    int width = 1920;
    int height = 1080;
    int profile = 100; // 66 baseline, 77 main, 100 high
    int log2MaxFrameNum = 4;
    int pocType = 0;
    int log2MaxPocLsb = 6;
    int refs = 3;         // default active references (PPS)
    int maxRefFrames = 3; // decoded picture buffer size (SPS max_num_ref_frames)
    int reorderFrames = 3; // pictures decoded ahead of display (VUI max_num_reorder_frames)
    bool cabac = true;
    bool dct8x8 = true;
    bool weightP = false;
    int weightBipred = 0;
    int initQp = 26;
    int chromaQpOffset = 0;
};

QByteArray writeH264ParameterSets(const SpsGuess &guess);

struct GuessResult
{
    QByteArray annexBParams;
    QSize size;
    int tried = 0;
};

// Searches a small set of plausible H.264 SPS/PPS pairs and keeps the first one that decodes
// the first carved pictures without errors. `size` limits the search to one frame size; empty
// tries the common camera and phone sizes. Blocking and possibly slow (hundreds of trial
// decodes); polls `cancel`.
GuessResult guessH264ParameterSets(RepairFile &file, const CarveResult &carve, QSize size,
                                   const std::atomic<bool> *cancel = nullptr,
                                   const std::function<void(double)> &progress = {});

// Whether `params` decode the first carved pictures cleanly; `decodedSize` receives their size.
bool parameterSetsDecode(RepairFile &file, const CarveResult &carve, const QByteArray &params,
                         QSize *decodedSize = nullptr, double *fps = nullptr);

} // namespace drift::repair
