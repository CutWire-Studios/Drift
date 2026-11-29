#pragma once

#include "core/project/SubtitleCue.h"
#include "core/text/TextStyle.h"

#include <QList>

#include <memory>

namespace drift {

// One screenful of a captioned track. `cue` is what is on screen, its times relative to the clip;
// the animation window is the whole page, so an accumulating page plays its In once.
struct CaptionPage
{
    SubtitleCue cue;
    TimeUs windowStartUs = 0;
    TimeUs windowEndUs = 0;
};

// Re-pages `cues` by `layout` (chunking, words per line, lines per page, max chars, pause break),
// from the cues' words, measured or estimated. Chunking Cues keeps the cues one to one.
QList<CaptionPage> captionPagesFor(const QList<SubtitleCue> &cues, const CaptionLayout &layout);

// The style a cue is shown in: the clip's own, or the cue's pack with its override laid over, then
// the layout's case. A cue naming a pack that no longer exists falls back to the clip's style.
TextStyle captionCueStyle(const TextStyle &clipStyle, const SubtitleCue &cue);

// Pages for a whole subtitle clip: consecutive cues sharing a style are paged by that style's
// layout, and every page carries its group's style. Cached, so the compositor can ask per frame.
std::shared_ptr<const QList<CaptionPage>> captionPagesForClip(const TextStyle &clipStyle,
                                                              const QList<SubtitleCue> &cues);

// True when the clip renders exactly its cues in its own style, so the pages are not needed.
bool captionIsPlain(const TextStyle &clipStyle, const QList<SubtitleCue> &cues);

const CaptionPage *captionPageAt(const QList<CaptionPage> &pages, TimeUs localUs);

} // namespace drift
