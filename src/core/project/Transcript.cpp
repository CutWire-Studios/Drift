#include "core/project/sources/SourcesJson.h"

#include <QDebug>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace drift {

namespace {

QChar typeCode(TranscriptTokenType type)
{
    switch (type) {
    case TranscriptTokenType::Word: return QLatin1Char('w');
    case TranscriptTokenType::Spacing: return QLatin1Char('s');
    case TranscriptTokenType::AudioEvent: return QLatin1Char('e');
    case TranscriptTokenType::Filler: return QLatin1Char('f');
    }
    return QLatin1Char('w');
}

TranscriptTokenType typeFromCode(QChar c)
{
    switch (c.toLatin1()) {
    case 's': return TranscriptTokenType::Spacing;
    case 'e': return TranscriptTokenType::AudioEvent;
    case 'f': return TranscriptTokenType::Filler;
    default: return TranscriptTokenType::Word;
    }
}

QString stripForMatch(const QString &text)
{
    QString out;
    out.reserve(text.size());
    for (const QChar c : text) {
        if (c.isLetterOrNumber())
            out.append(c.toLower());
    }
    return out;
}

} // namespace

SourceFingerprint SourceFingerprint::of(const QString &path)
{
    SourceFingerprint fp;
    fp.path = path;
    const QFileInfo info(path);
    if (info.exists()) {
        fp.size = info.size();
        fp.mtimeMs = info.lastModified().toMSecsSinceEpoch();
    }
    return fp;
}

bool SourceFingerprint::matches(const QString &otherPath) const
{
    const QFileInfo info(otherPath);
    if (!info.exists())
        return otherPath == path;
    // Size is the strong signal; mtime alone changes on copy/sync, so only a size match with a
    // differing path and mtime still counts as the same media.
    if (info.size() != size)
        return false;
    return otherPath == path || info.lastModified().toMSecsSinceEpoch() == mtimeMs;
}

bool isSpeechToken(const TranscriptWord &word)
{
    return word.type == TranscriptTokenType::Word || word.type == TranscriptTokenType::Filler;
}

QString transcriptTokenTypeToString(TranscriptTokenType type)
{
    switch (type) {
    case TranscriptTokenType::Word: return QStringLiteral("word");
    case TranscriptTokenType::Spacing: return QStringLiteral("spacing");
    case TranscriptTokenType::AudioEvent: return QStringLiteral("event");
    case TranscriptTokenType::Filler: return QStringLiteral("filler");
    }
    return QStringLiteral("word");
}

bool isFillerWord(const QString &text)
{
    static const QSet<QString> fillers{
        QStringLiteral("um"),  QStringLiteral("umm"), QStringLiteral("uh"),  QStringLiteral("uhh"),
        QStringLiteral("erm"), QStringLiteral("er"),  QStringLiteral("ah"),  QStringLiteral("hmm"),
        QStringLiteral("hm"),  QStringLiteral("mm"),  QStringLiteral("mhm"), QStringLiteral("uhm"),
    };
    return fillers.contains(stripForMatch(text));
}

QList<int> Transcript::wordsInRange(TimeUs inUs, TimeUs outUs) const
{
    QList<int> out;
    auto it = std::lower_bound(words.cbegin(), words.cend(), inUs,
                               [](const TranscriptWord &w, TimeUs t) { return w.endUs <= t; });
    // Tokens are sorted by start, not end; a long token can end after a later one starts, so step
    // back over any that still reach into the range.
    while (it != words.cbegin() && std::prev(it)->endUs > inUs)
        --it;
    for (; it != words.cend() && it->startUs < outUs; ++it) {
        if (it->endUs > inUs || (it->endUs == it->startUs && it->startUs >= inUs))
            out.append(static_cast<int>(it - words.cbegin()));
    }
    return out;
}

int Transcript::speechTokenCount() const
{
    return static_cast<int>(std::count_if(words.cbegin(), words.cend(), isSpeechToken));
}

QJsonObject Transcript::toJson() const
{
    return QJsonDocument::fromJson(json::write(*this)).object();
}

TranscriptPtr Transcript::fromJson(const QJsonObject &obj)
{
    const Expected<Transcript> transcript = json::readGeneric<Transcript>(json::toGeneric(obj));
    if (!transcript)
        return nullptr;
    return std::make_shared<const Transcript>(*transcript);
}

namespace json::wire {

TranscriptJson transcriptToWire(const Transcript &t)
{
    // Columns rather than an object per token: an hour of speech is ~10k tokens, and this keeps
    // it to a few hundred KB inside the project file.
    TranscriptJson out;
    out.engine = t.engine;
    out.language = t.language;
    out.createdAt = t.createdAt;
    out.sourcePath = t.source.path;
    out.sourceSize = t.source.size;
    out.sourceMtime = t.source.mtimeMs;
    out.aligned = t.wordTimingsAligned;
    out.diarized = t.diarized;
    std::vector<int> speakerCol;
    std::vector<double> confidences;
    std::vector<int> interpolated;
    bool anySpeaker = false;
    bool anyConfidence = false;
    out.k.reserve(t.words.size());
    for (int i = 0; i < t.words.size(); ++i) {
        const TranscriptWord &w = t.words.at(i);
        out.t.push_back(w.startUs / kUsPerMs);
        out.d.push_back((w.endUs - w.startUs) / kUsPerMs);
        out.x.push_back(w.text);
        speakerCol.push_back(w.speaker);
        anySpeaker |= w.speaker >= 0;
        confidences.push_back(std::isnan(w.confidence) ? -1.0 : std::round(w.confidence * 1000.0) / 1000.0);
        anyConfidence |= !std::isnan(w.confidence);
        out.k.append(typeCode(w.type));
        if (w.interpolated)
            interpolated.push_back(i);
    }
    if (anySpeaker)
        out.s = std::move(speakerCol);
    if (anyConfidence)
        out.c = std::move(confidences);
    if (!interpolated.empty())
        out.i = std::move(interpolated);
    if (!t.speakers.isEmpty())
        out.speakers = std::vector<TranscriptSpeaker>(t.speakers.begin(), t.speakers.end());
    return out;
}

bool transcriptFromWire(Transcript &t, const TranscriptJson &in)
{
    if (in.t.size() != in.d.size() || in.t.size() != in.x.size())
        return false;
    t = Transcript{};
    t.engine = in.engine;
    t.language = in.language;
    t.createdAt = in.createdAt;
    t.source.path = in.sourcePath;
    t.source.size = in.sourceSize;
    t.source.mtimeMs = in.sourceMtime;
    t.wordTimingsAligned = in.aligned;
    t.diarized = in.diarized;
    if (in.speakers)
        t.speakers = QList<TranscriptSpeaker>(in.speakers->begin(), in.speakers->end());
    t.words.reserve(qsizetype(in.t.size()));
    for (size_t i = 0; i < in.t.size(); ++i) {
        TranscriptWord w;
        w.startUs = in.t[i] * kUsPerMs;
        w.endUs = w.startUs + in.d[i] * kUsPerMs;
        w.text = in.x[i];
        if (in.s && i < in.s->size())
            w.speaker = static_cast<qint16>((*in.s)[i]);
        if (in.c && i < in.c->size() && (*in.c)[i] >= 0)
            w.confidence = static_cast<float>((*in.c)[i]);
        if (i < size_t(in.k.size()))
            w.type = typeFromCode(in.k.at(qsizetype(i)));
        t.words.append(w);
    }
    if (in.i) {
        for (const int idx : *in.i) {
            if (idx >= 0 && idx < t.words.size())
                t.words[idx].interpolated = true;
        }
    }
    return true;
}

} // namespace json::wire

QJsonObject toJson(const SourceRange &range)
{
    return QJsonDocument::fromJson(json::write(range)).object();
}

Expected<SourceRange> sourceRangeFromJson(const QJsonObject &object)
{
    if (object.isEmpty())
        return SourceRange{};
    Expected<SourceRange> range = json::readGeneric<SourceRange>(json::toGeneric(object));
    if (!range)
        qWarning().noquote() << "Unreadable source range:" << range.error();
    return range;
}

QJsonObject toJson(const SourceMarker &marker)
{
    return QJsonDocument::fromJson(json::write(marker)).object();
}

Expected<SourceMarker> sourceMarkerFromJson(const QJsonObject &object)
{
    if (object.isEmpty())
        return SourceMarker{};
    Expected<SourceMarker> marker = json::readGeneric<SourceMarker>(json::toGeneric(object));
    if (!marker)
        qWarning().noquote() << "Unreadable source marker:" << marker.error();
    return marker;
}

QList<TranscriptPhrase> packTranscriptPhrases(const Transcript &transcript, TimeUs inUs, TimeUs outUs,
                                              TimeUs breakOnGapUs, int maxWords, bool includeFillers,
                                              bool includeEvents)
{
    QList<TranscriptPhrase> phrases;
    TranscriptPhrase cur;
    int count = 0;
    auto flush = [&] {
        if (cur.firstWord >= 0) {
            cur.text = cur.text.trimmed();
            phrases.append(cur);
        }
        cur = TranscriptPhrase{};
        count = 0;
    };

    for (const int i : transcript.wordsInRange(inUs, outUs)) {
        const TranscriptWord &w = transcript.words.at(i);
        if (w.type == TranscriptTokenType::Spacing)
            continue;
        if (w.type == TranscriptTokenType::AudioEvent) {
            if (!includeEvents)
                continue;
            flush();
            cur = {w.startUs, w.endUs, w.speaker, w.text, i, i};
            flush();
            continue;
        }
        if (w.type == TranscriptTokenType::Filler && !includeFillers)
            continue;
        if (cur.firstWord >= 0
            && (w.startUs - cur.endUs >= breakOnGapUs || w.speaker != cur.speaker
                || (maxWords > 0 && count >= maxWords)))
            flush();
        if (cur.firstWord < 0) {
            cur.startUs = w.startUs;
            cur.speaker = w.speaker;
            cur.firstWord = i;
        }
        cur.endUs = std::max(cur.endUs, w.endUs);
        cur.lastWord = i;
        const QString text = w.text.trimmed();
        if (!cur.text.isEmpty() && !text.isEmpty() && !text.front().isPunct())
            cur.text += QLatin1Char(' ');
        cur.text += text;
        ++count;
    }
    flush();
    return phrases;
}

QList<SubtitleCue> cuesFromTranscript(const Transcript &transcript, TimeUs inUs, TimeUs outUs,
                                      int maxLineWidth, int maxLineCount, int maxWordsPerCue)
{
    // One cue per word, then the existing packer: it re-splits each cue into words, and a
    // single-word cue keeps its measured timing exactly.
    QList<SubtitleCue> perWord;
    for (const int i : transcript.wordsInRange(inUs, outUs)) {
        const TranscriptWord &w = transcript.words.at(i);
        if (w.type != TranscriptTokenType::Word && w.type != TranscriptTokenType::Filler)
            continue;
        const QString text = w.text.trimmed();
        if (text.isEmpty())
            continue;
        SubtitleCue cue;
        cue.startUs = std::max(w.startUs, inUs);
        cue.endUs = std::min(std::max(w.endUs, w.startUs + 1), outUs);
        if (cue.endUs <= cue.startUs)
            continue;
        cue.text = perWord.isEmpty() ? text : QLatin1Char(' ') + text;
        CueWord word;
        word.endUs = cue.endUs - cue.startUs;
        word.text = text;
        if (!std::isnan(w.confidence))
            word.confidence = w.confidence;
        cue.words.append(word);
        perWord.append(cue);
    }
    return packSubtitleCues(perWord, maxLineWidth, maxLineCount, maxWordsPerCue);
}

} // namespace drift

namespace drift::json {

template Expected<Transcript> read<Transcript>(QByteArrayView);
template QByteArray write<Transcript>(const Transcript &, bool);

} // namespace drift::json
