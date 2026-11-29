#pragma once

#include "core/project/SubtitleCue.h"
#include "core/text/TextStyle.h"

#include <QList>
#include <QString>
#include <QStringList>

namespace drift {

// Emphasis role per word: 2 for a keyword, 3 for a number or currency, 4 for a capitalised name,
// -1 for a word left alone. Deterministic; ignores locks. Roughly one word in four at most.
QList<int> captionEmphasisRoles(const QList<CueWord> &words);

// The emoji for a word ("money" -> money bag), or an empty string. Bundled English map.
QString captionEmojiForWord(const QString &word);
// The distinct emoji of the bundled map, for pickers.
QStringList captionEmojiChoices();

// Auto-sets roles 2-4 on the unlocked words of cues [firstCue, lastCue] (-1 = all) and, when
// `emoji` is set, at most one emoji per caption page of `clipStyle`'s layout; without it the
// unlocked emoji are cleared. `roles` false leaves the roles as they are. Locked words are never touched. Returns the number of words changed.
int applyCaptionEmphasis(QList<SubtitleCue> &cues, const TextStyle &clipStyle, int firstCue, int lastCue,
                         bool emoji, bool roles = true);

} // namespace drift
