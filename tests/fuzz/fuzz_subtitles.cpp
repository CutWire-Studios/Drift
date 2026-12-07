#include "FuzzCommon.h"

#include "core/interchange/subtitles/SrtIO.h"
#include "core/interchange/subtitles/VttIO.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    fuzzEnsureApp();
    const QString text = QString::fromUtf8(reinterpret_cast<const char *>(data), static_cast<qsizetype>(size));
    QList<drift::SubtitleCue> cues;
    (void)drift::parseSrt(text, &cues);
    (void)drift::parseSrtDetailed(text);
    cues.clear();
    (void)drift::parseVtt(text, &cues);
    (void)drift::parseVttDetailed(text);
    return 0;
}
