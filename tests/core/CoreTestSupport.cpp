#include "CoreTestSupport.h"

#include "core/base/Time.h"

drift::Track namedTrack(drift::TrackType type, const QString &id)
{
    drift::Track track{.id = {}, .type = type, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}};
    track.id = id;
    return track;
}

namespace {

drift::TranscriptWord tw(double s, double e, const QString &text, int speaker = -1,
                         drift::TranscriptTokenType type = drift::TranscriptTokenType::Word)
{
    drift::TranscriptWord w;
    w.startUs = drift::secondsToUs(s);
    w.endUs = drift::secondsToUs(e);
    w.text = text;
    w.speaker = static_cast<qint16>(speaker);
    w.type = type;
    return w;
}

} // namespace

std::shared_ptr<drift::Transcript> sampleTranscript()
{
    auto t = std::make_shared<drift::Transcript>();
    t->engine = QStringLiteral("test");
    t->language = QStringLiteral("en");
    t->wordTimingsAligned = true;
    t->diarized = true;
    t->speakers = {{QStringLiteral("S1"), QStringLiteral("Speaker 1")},
                   {QStringLiteral("S2"), QStringLiteral("Speaker 2")}};
    t->words = {
        tw(0.50, 0.80, QStringLiteral("Hello"), 0),
        tw(0.80, 0.85, QStringLiteral(" "), 0, drift::TranscriptTokenType::Spacing),
        tw(0.85, 1.20, QStringLiteral("world."), 0),
        tw(1.30, 1.50, QStringLiteral("um"), 0, drift::TranscriptTokenType::Filler),
        tw(2.50, 2.90, QStringLiteral("(laughter)"), -1, drift::TranscriptTokenType::AudioEvent),
        tw(3.00, 3.30, QStringLiteral("Next"), 1),
        tw(3.30, 3.60, QStringLiteral("speaker,"), 1),
        tw(3.60, 3.90, QStringLiteral("here"), 1),
    };
    t->words[2].confidence = 0.75f;
    t->words[5].interpolated = true;
    return t;
}
