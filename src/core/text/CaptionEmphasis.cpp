#include "core/text/CaptionEmphasis.h"

#include "core/text/CaptionPages.h"

#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <algorithm>

namespace drift {

namespace {

const QSet<QString> &stopWords()
{
    static const QSet<QString> words = [] {
        const char *list[] = {
            "a", "an", "the", "and", "or", "but", "if", "then", "so", "of", "to", "in", "on", "at", "by", "for",
            "with", "from", "up", "down", "out", "over", "under", "again", "about", "into", "through", "during",
            "before", "after", "above", "below", "is", "am", "are", "was", "were", "be", "been", "being", "have",
            "has", "had", "having", "do", "does", "did", "doing", "will", "would", "shall", "should", "can",
            "could", "may", "might", "must", "i", "me", "my", "myself", "we", "our", "ours", "you", "your", "yours",
            "he", "him", "his", "she", "her", "hers", "it", "its", "they", "them", "their", "what", "which", "who",
            "whom", "this", "that", "these", "those", "here", "there", "when", "where", "why", "how", "all", "any",
            "both", "each", "few", "more", "most", "other", "some", "such", "no", "nor", "not", "only", "own",
            "same", "than", "too", "very", "just", "also", "yeah", "okay", "like", "really", "got", "get", "going",
            "gonna", "wanna", "because", "while", "until", "once", "now", "even", "still", "much", "many",
            "don't", "can't", "won't", "isn't", "aren't", "wasn't", "didn't", "doesn't", "i'm", "i'd", "i'll",
            "i've", "you're", "you'd", "you'll", "you've", "we're", "we'd", "we'll", "we've", "they're", "they'd",
            "they'll", "they've", "it's", "that's", "there's", "here's", "let's", "he's", "she's", "what's",
        };
        QSet<QString> out;
        for (const char *w : list)
            out.insert(QString::fromLatin1(w));
        return out;
    }();
    return words;
}

QString normalized(const QString &word)
{
    QString out;
    for (const QChar c : word) {
        if (c == QChar(0x2019))
            out.append(QLatin1Char('\''));
        else if (!c.isPunct() || c == QLatin1Char('\'') || c == QLatin1Char('-'))
            out.append(c.toLower());
    }
    return out;
}

bool isCurrency(QChar c)
{
    return c == QLatin1Char('$') || c == QLatin1Char('%') || c.category() == QChar::Symbol_Currency;
}

const QHash<QString, QString> &emojiMap()
{
    static const QHash<QString, QString> map = [] {
        QHash<QString, QString> out;
        QFile file(QStringLiteral(":/caption-emoji/en.json"));
        if (file.open(QIODevice::ReadOnly)) {
            const QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();
            for (auto it = object.constBegin(); it != object.constEnd(); ++it)
                out.insert(it.key(), it.value().toString());
        }
        return out;
    }();
    return map;
}

} // namespace

QList<int> captionEmphasisRoles(const QList<CueWord> &words)
{
    struct Pick
    {
        int index;
        double score;
        int role;
    };
    QList<Pick> picks;
    for (int i = 0; i < words.size(); ++i) {
        const CueWord &w = words.at(i);
        if (w.confidence >= 0.f && w.confidence < 0.4f)
            continue;
        const QString token = normalized(w.text);
        if (token.isEmpty() || stopWords().contains(token))
            continue;
        const bool number = std::any_of(w.text.begin(), w.text.end(), [](QChar c) { return c.isDigit() || isCurrency(c); });
        const bool afterSentenceEnd = i > 0 && !words.at(i - 1).text.isEmpty()
                                      && QStringLiteral(".!?").contains(words.at(i - 1).text.back());
        const QString letters = w.text.trimmed();
        const bool name = !number && i > 0 && !afterSentenceEnd && !letters.isEmpty() && letters.front().isUpper();
        const bool shout = letters.size() > 1 && letters == letters.toUpper() && letters.front().isLetter();
        double score = std::clamp((static_cast<double>(token.size()) - 3) * 0.4, 0.0, 2.4);
        if (number)
            score += 4.0;
        if (name)
            score += 2.0;
        if (shout)
            score += 1.5;
        if (score >= 1.6)
            picks.append({i, score, number ? 3 : (name ? 4 : 2)});
    }
    std::stable_sort(picks.begin(), picks.end(), [](const Pick &a, const Pick &b) { return a.score > b.score; });
    const qsizetype limit = std::max<qsizetype>(1, (words.size() + 3) / 4);
    QList<int> roles(words.size(), -1);
    for (int k = 0; k < picks.size() && k < limit; ++k)
        roles[picks.at(k).index] = picks.at(k).role;
    return roles;
}

QStringList captionEmojiChoices()
{
    QStringList out;
    for (const QString &value : emojiMap()) {
        if (!out.contains(value))
            out.append(value);
    }
    return out;
}

QString captionEmojiForWord(const QString &word)
{
    QString token = normalized(word);
    if (token.endsWith(QStringLiteral("'s")))
        token.chop(2);
    const QHash<QString, QString> &map = emojiMap();
    if (map.contains(token))
        return map.value(token);
    if (token.endsWith(QLatin1Char('s')) && map.contains(token.chopped(1)))
        return map.value(token.chopped(1));
    return {};
}

int applyCaptionEmphasis(QList<SubtitleCue> &cues, const TextStyle &clipStyle, int firstCue, int lastCue,
                         bool emoji, bool roles)
{
    const int from = std::max(0, firstCue);
    const qsizetype to = lastCue < 0 ? cues.size() - 1 : std::min<qsizetype>(lastCue, cues.size() - 1);
    for (SubtitleCue &cue : cues) {
        if (cue.words.isEmpty() && !cue.text.trimmed().isEmpty())
            cue.words = cueWordsOrEstimated(cue);
    }
    const QList<SubtitleCue> before = cues;
    for (int c = from; c <= to; ++c) {
        QList<CueWord> &words = cues[c].words;
        const QList<int> scored = captionEmphasisRoles(words);
        for (int i = 0; i < words.size(); ++i) {
            CueWord &w = words[i];
            if (w.locked)
                continue;
            const int role = scored.at(i);
            if (roles && (role >= 2 || w.role >= 2))
                w.role = role;
            w.emoji.clear();
        }
    }

    struct Slot
    {
        int cue;
        int word;
        QString key;
    };
    QList<Slot> flat;
    for (int c = 0; c < cues.size(); ++c) {
        for (int i = 0; i < cues.at(c).words.size(); ++i)
            flat.append({c, i, normalized(cues.at(c).words.at(i).text)});
    }
    const std::shared_ptr<const QList<CaptionPage>> pages =
        emoji ? captionPagesForClip(clipStyle, cues) : std::make_shared<const QList<CaptionPage>>();
    int next = 0;
    for (int p = 0; p < pages->size(); ++p) {
        // A building page repeats under one window; its last step holds every word.
        if (p + 1 < pages->size() && pages->at(p + 1).windowStartUs == pages->at(p).windowStartUs
            && pages->at(p + 1).windowEndUs == pages->at(p).windowEndUs)
            continue;
        bool taken = false;
        Slot *pick = nullptr;
        for (const CueWord &pw : pages->at(p).cue.words) {
            const QString key = normalized(pw.text);
            while (next < flat.size() && flat.at(next).key != key)
                ++next;
            if (next >= flat.size())
                break;
            Slot &slot = flat[next++];
            const CueWord &w = cues.at(slot.cue).words.at(slot.word);
            if (w.locked && !w.emoji.isEmpty())
                taken = true;
            if (!pick && !w.locked && slot.cue >= from && slot.cue <= to && !captionEmojiForWord(w.text).isEmpty())
                pick = &slot;
        }
        if (!taken && pick) {
            CueWord &w = cues[pick->cue].words[pick->word];
            w.emoji = captionEmojiForWord(w.text);
        }
    }
    int changed = 0;
    for (int c = 0; c < cues.size(); ++c) {
        for (int i = 0; i < cues.at(c).words.size(); ++i) {
            const CueWord &a = cues.at(c).words.at(i);
            const CueWord &b = before.at(c).words.at(i);
            if (a.role != b.role || a.emoji != b.emoji)
                ++changed;
        }
    }
    return changed;
}

} // namespace drift
