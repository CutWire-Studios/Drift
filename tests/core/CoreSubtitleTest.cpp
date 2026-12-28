#include <QtTest>

#include "core/project/Project.h"
#include "core/text/CaptionEmphasis.h"
#include "core/text/CaptionPages.h"
#include "core/interchange/subtitles/SrtIO.h"
#include "core/interchange/subtitles/VttIO.h"
#include "core/project/SubtitleCue.h"
#include "core/project/SubtitleTiming.h"
#include "core/project/Transcript.h"
#include "core/edit/commands/ProjectCommands.h"
#include "core/text/animation/TextAnimationPreset.h"
#include "core/text/animation/TextAnimator.h"
#include "core/project/sources/Model3dSource.h"
#include "core/project/sources/VectorSource.h"
#include "core/edit/TimelineOps.h"
#include "CoreTestSupport.h"
#include "CoreTest.h"

#include <QJsonArray>
#include <QJsonObject>

void CoreTest::subtitleCueSerialization()
{
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Subtitle, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});

    drift::Clip clip;
    clip.id = QStringLiteral("clip-subtitle");
    clip.type = drift::ClipType::Subtitle;
    clip.name = QStringLiteral("Subtitles (2)");
    clip.timelineStart = 0;
    clip.timelineDuration = drift::secondsToUs(30.0);
    clip.subtitleCues = {
        {drift::secondsToUs(1.0), drift::secondsToUs(4.0), QStringLiteral("Hello"), {}, {}, {}, {}},
        {drift::secondsToUs(5.0), drift::secondsToUs(8.0), QStringLiteral("World"), QStringLiteral("asset-1"), {}, {}, {}},
    };
    project.tracks()[0].clips.append(clip);

    const QJsonObject json = project.toJson();
    const auto loadedParsed = drift::Project::fromJson(json);

    QVERIFY2(loadedParsed.has_value(), loadedParsed ? "" : qPrintable(loadedParsed.error()));
    const drift::Project loaded = *loadedParsed;
    const drift::Clip &loadedClip = loaded.tracks()[0].clips[0];
    QCOMPARE(loadedClip.type, drift::ClipType::Subtitle);
    QCOMPARE(loadedClip.subtitleCues.size(), 2);
    QCOMPARE(loadedClip.subtitleCues[0].text, QStringLiteral("Hello"));
    QCOMPARE(loadedClip.subtitleCues[1].startUs, drift::secondsToUs(5.0));
    QVERIFY(loadedClip.subtitleCues[0].source.isEmpty());
    QCOMPARE(loadedClip.subtitleCues[1].source, QStringLiteral("asset-1"));
}

void CoreTest::subtitleCueWordsRoundTripAndLegacy()
{
    QCOMPARE(drift::Project::kCurrentVersion, 57);
    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Subtitle, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("clip-subtitle");
    clip.type = drift::ClipType::Subtitle;
    clip.timelineDuration = drift::secondsToUs(10.0);
    drift::SubtitleCue withWords{drift::secondsToUs(1.0), drift::secondsToUs(3.0), QStringLiteral("Hello world"), {}, {}, {}, {}};
    drift::CueWord a{0, drift::secondsToUs(0.5), QStringLiteral("Hello"), -1, {}, false, {}};
    a.role = 2;
    a.emoji = QStringLiteral("x");
    drift::CueWord b{drift::secondsToUs(0.7), drift::secondsToUs(2.0), QStringLiteral("world"), -1, {}, false, {}};
    b.hidden = true;
    b.style = drift::WordStyleOverride{QStringLiteral("#ff0000"), 1.5};
    withWords.words = {a, b};
    clip.subtitleCues = {withWords,
                         {drift::secondsToUs(4.0), drift::secondsToUs(5.0), QStringLiteral("Plain"), {}, {}, {}, {}}};
    project.tracks()[0].clips.append(clip);

    QJsonObject json = project.toJson();
    QCOMPARE(json.value(QStringLiteral("version")).toInt(), drift::Project::kCurrentVersion);
    const auto parsed = drift::Project::fromJson(json);
    QVERIFY2(parsed.has_value(), parsed ? "" : qPrintable(parsed.error()));
    drift::Project loaded = *parsed;
    const auto &cues = loaded.tracks()[0].clips[0].subtitleCues;
    QCOMPARE(cues[0].words, withWords.words);
    QVERIFY(cues[1].words.isEmpty());

    QJsonArray cueArray = json.value(QStringLiteral("tracks")).toArray().at(0).toObject()
                              .value(QStringLiteral("clips")).toArray().at(0).toObject()
                              .value(QStringLiteral("subtitleCues")).toArray();
    QVERIFY(!cueArray.at(1).toObject().contains(QStringLiteral("words")));

    QJsonObject legacyCue = cueArray.at(0).toObject();
    legacyCue.remove(QStringLiteral("words"));
    cueArray[0] = legacyCue;
    QJsonObject clipJson = json.value(QStringLiteral("tracks")).toArray().at(0).toObject()
                               .value(QStringLiteral("clips")).toArray().at(0).toObject();
    clipJson.insert(QStringLiteral("subtitleCues"), cueArray);
    QJsonObject trackJson = json.value(QStringLiteral("tracks")).toArray().at(0).toObject();
    trackJson.insert(QStringLiteral("clips"), QJsonArray{clipJson});
    json.insert(QStringLiteral("tracks"), QJsonArray{trackJson});
    json.insert(QStringLiteral("version"), 35);
    const auto legacyParsed = drift::Project::fromJson(json);
    QVERIFY2(legacyParsed.has_value(), legacyParsed ? "" : qPrintable(legacyParsed.error()));
    loaded = *legacyParsed;
    QVERIFY(loaded.tracks()[0].clips[0].subtitleCues[0].words.isEmpty());
    QCOMPARE(loaded.tracks()[0].clips[0].subtitleCues[0].text, QStringLiteral("Hello world"));
}

namespace {

// "one two ... " eight words, 0.5 s each from 0, in a single cue.
QList<drift::SubtitleCue> captionTestCues(const QString &text = QStringLiteral("One two, three four five six seven eight."))
{
    drift::SubtitleCue cue{0, drift::secondsToUs(4.0), text, {}, {}, {}, {}};
    int i = 0;
    for (const QString &token : text.split(QLatin1Char(' '))) {
        cue.words.append({drift::secondsToUs(0.5 * i), drift::secondsToUs(0.5 * i + 0.4), token, -1, {}, false, {}});
        ++i;
    }
    return {cue};
}
} // namespace

void CoreTest::captionChunkingModes()
{
    const QList<drift::SubtitleCue> cues = captionTestCues();
    drift::CaptionLayout layout;

    QCOMPARE(drift::captionPagesFor(cues, layout).size(), 1);

    layout.chunking = drift::CaptionChunking::Page;
    layout.wordsPerLine = 2;
    layout.linesPerPage = 2;
    layout.maxChars = 40;
    QList<drift::CaptionPage> pages = drift::captionPagesFor(cues, layout);
    QCOMPARE(pages.size(), 2);
    QCOMPARE(pages.at(0).cue.text, QStringLiteral("One two,\nthree four"));
    QCOMPARE(pages.at(0).cue.words.size(), 4);
    QCOMPARE(pages.at(1).cue.text, QStringLiteral("five six\nseven eight."));
    QCOMPARE(pages.at(1).cue.startUs, drift::secondsToUs(2.0));
    QVERIFY(pages.at(0).cue.endUs >= drift::secondsToUs(1.9));

    layout.hidePunctuation = true;
    pages = drift::captionPagesFor(cues, layout);
    QCOMPARE(pages.at(0).cue.text, QStringLiteral("One two\nthree four"));
    QCOMPARE(pages.at(1).cue.text, QStringLiteral("five six\nseven eight"));
    layout.hidePunctuation = false;

    layout.chunking = drift::CaptionChunking::KaraokeLine;
    pages = drift::captionPagesFor(cues, layout);
    QCOMPARE(pages.size(), 4);
    QCOMPARE(pages.at(1).cue.text, QStringLiteral("three four"));

    layout.chunking = drift::CaptionChunking::SingleWord;
    pages = drift::captionPagesFor(cues, layout);
    QCOMPARE(pages.size(), 8);
    QCOMPARE(pages.at(2).cue.text, QStringLiteral("three"));
    QCOMPARE(pages.at(2).cue.startUs, drift::secondsToUs(1.0));

    layout.chunking = drift::CaptionChunking::Accumulate;
    pages = drift::captionPagesFor(cues, layout);
    QCOMPARE(pages.size(), 8);
    QCOMPARE(pages.at(0).cue.text, QStringLiteral("One"));
    QCOMPARE(pages.at(2).cue.text, QStringLiteral("One two,\nthree"));
    QCOMPARE(pages.at(2).cue.words.size(), 3);
    QCOMPARE(pages.at(2).windowStartUs, 0);
    QCOMPARE(pages.at(3).windowEndUs, pages.at(0).windowEndUs);
    QCOMPARE(drift::activeWordIndexAt(pages.at(2).cue, drift::secondsToUs(1.1)), 2);
    QVERIFY(drift::captionPageAt(pages, drift::secondsToUs(0.7)) == &pages.at(1));

    drift::TextStyle clipStyle;
    clipStyle.caption = layout;
    QCOMPARE(drift::captionPagesForClip(clipStyle, cues)->size(), 8);
    QVERIFY(!drift::captionIsPlain(clipStyle, cues));
    QVERIFY(drift::captionIsPlain(drift::TextStyle{}, cues));
}

void CoreTest::captionCueStyleRoundTrip()
{
    drift::TextStyle style;
    style.caption.chunking = drift::CaptionChunking::Accumulate;
    style.caption.wordsPerLine = 3;
    style.caption.positionY = 0.7;
    style.caption.caseOverride = drift::TextCase::Upper;
    style.caption.emoji = drift::CaptionEmoji::Above;
    style.caption.autoEmphasis = true;
    const drift::TextStyle back = drift::textStyleFromJson(drift::textStyleToJson(style)).value();
    QCOMPARE(back.caption, style.caption);
    QVERIFY(!drift::textStyleToJson(drift::TextStyle{}).contains(QStringLiteral("caption")));

    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Subtitle, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.id = QStringLiteral("c");
    clip.type = drift::ClipType::Subtitle;
    clip.timelineDuration = drift::secondsToUs(10.0);
    drift::SubtitleCue styled{0, drift::secondsToUs(2.0), QStringLiteral("hello there"), {}, {}, {}, {}};
    styled.styleId = QStringLiteral("hormozi");
    styled.styleOverride = QJsonObject{{QStringLiteral("pixelSize"), 120}};
    drift::SubtitleCue plain{drift::secondsToUs(3.0), drift::secondsToUs(4.0), QStringLiteral("plain"), {}, {}, {}, {}};
    clip.subtitleCues = {styled, plain};
    project.tracks()[0].clips.append(clip);

    const auto parsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(parsed.has_value(), parsed ? "" : qPrintable(parsed.error()));
    const drift::Project &loaded = *parsed;
    const auto &cues = loaded.tracks()[0].clips[0].subtitleCues;
    QCOMPARE(cues[0].styleId, QStringLiteral("hormozi"));
    QCOMPARE(cues[0].styleOverride.value(QStringLiteral("pixelSize")).toInt(), 120);
    QVERIFY(cues[1].styleId.isEmpty() && cues[1].styleOverride.isEmpty());

    const drift::TextStyle clipStyle;
    const drift::TextStyle shown = drift::captionCueStyle(clipStyle, cues[0]);
    QCOMPARE(shown.pixelSize, 120);
    QCOMPARE(shown.fontFamily, drift::textPresetForId(QStringLiteral("hormozi"))->style.fontFamily);
    QCOMPARE(shown.textCase, drift::TextCase::Upper);
    QCOMPARE(drift::captionCueStyle(clipStyle, cues[1]).pixelSize, clipStyle.pixelSize);
    QVERIFY(!drift::captionIsPlain(clipStyle, cues));

    const auto pages = drift::captionPagesForClip(clipStyle, cues);
    QVERIFY(pages->size() >= 2);
    QCOMPARE(pages->first().cue.styleId, QStringLiteral("hormozi"));
    QVERIFY(pages->last().cue.styleId.isEmpty());
    QCOMPARE(pages->last().cue.text, QStringLiteral("plain"));
}

namespace {
QList<drift::CueWord> wordsOf(const QString &text)
{
    QList<drift::CueWord> out;
    drift::TimeUs t = 0;
    for (const QString &token : text.split(QLatin1Char(' '))) {
        out.append({t, t + 500000, token, -1, {}, false, {}});
        t += 500000;
    }
    return out;
}
} // namespace

void CoreTest::captionPageCacheSeesWordStyleOverrides()
{
    drift::TextStyle clipStyle;
    clipStyle.caption.chunking = drift::CaptionChunking::Accumulate;
    clipStyle.caption.wordsPerLine = 2;
    drift::SubtitleCue cue{0, drift::secondsToUs(2.0), QStringLiteral("alpha beta gamma"), {}, {}, {}, {}};
    cue.words = wordsOf(QStringLiteral("alpha beta gamma"));
    cue.words[0].style = drift::WordStyleOverride{QStringLiteral("#ff0000"), 1.0};
    const auto red = drift::captionPagesForClip(clipStyle, {cue});
    QCOMPARE(red->first().cue.words.at(0).style->color, QStringLiteral("#ff0000"));
    cue.words[0].style = drift::WordStyleOverride{QStringLiteral("#00ff00"), 1.0};
    const auto green = drift::captionPagesForClip(clipStyle, {cue});
    QCOMPARE(green->first().cue.words.at(0).style->color, QStringLiteral("#00ff00"));
    cue.words[0].style = drift::WordStyleOverride{QStringLiteral("#00ff00"), 2.0};
    QCOMPARE(drift::captionPagesForClip(clipStyle, {cue})->first().cue.words.at(0).style->scale, 2.0);
}

void CoreTest::captionEmphasisScoresFixedSentences()
{
    QCOMPARE(drift::captionEmphasisRoles(wordsOf(QStringLiteral("We sold 500 units in Paris last summer"))),
             (QList<int>{-1, -1, 3, -1, -1, 4, -1, -1}));
    QList<drift::CueWord> words = wordsOf(QStringLiteral("This is an incredible opportunity"));
    QCOMPARE(drift::captionEmphasisRoles(words), (QList<int>{-1, -1, -1, 2, 2}));
    words[3].confidence = 0.2f;
    QCOMPARE(drift::captionEmphasisRoles(words), (QList<int>{-1, -1, -1, -1, 2}));
    QCOMPARE(drift::captionEmphasisRoles(wordsOf(QStringLiteral("Today Paris"))), (QList<int>{-1, 4}));
    QCOMPARE(drift::captionEmphasisRoles(wordsOf(QStringLiteral("it is a"))), (QList<int>{-1, -1, -1}));
}

void CoreTest::captionEmojiOnePerPageAndLocks()
{
    drift::TextStyle style;
    style.caption.chunking = drift::CaptionChunking::Page;
    style.caption.wordsPerLine = 2;
    style.caption.linesPerPage = 1;
    style.caption.maxChars = 100;
    style.caption.emoji = drift::CaptionEmoji::Inline;
    drift::SubtitleCue cue{0, drift::secondsToUs(2.0), QStringLiteral("money cash today fire"), {}, {}, {}, {}};
    cue.words = wordsOf(cue.text);
    QList<drift::SubtitleCue> cues{cue};

    QVERIFY(drift::applyCaptionEmphasis(cues, style, -1, -1, true) > 0);
    const QString money = drift::captionEmojiForWord(QStringLiteral("money"));
    const QString fire = drift::captionEmojiForWord(QStringLiteral("fire"));
    QVERIFY(!money.isEmpty() && !fire.isEmpty());
    QCOMPARE(cues[0].words[0].emoji, money);
    QVERIFY(cues[0].words[1].emoji.isEmpty());
    QVERIFY(cues[0].words[2].emoji.isEmpty());
    QCOMPARE(cues[0].words[3].emoji, fire);

    QList<drift::CaptionPage> pages = drift::captionPagesFor(cues, style.caption);
    QCOMPARE(pages.size(), 2);
    QCOMPARE(pages[0].cue.words.size(), 3);
    QCOMPARE(pages[0].cue.text, QStringLiteral("money %1 cash").arg(money));
    style.caption.emoji = drift::CaptionEmoji::Above;
    pages = drift::captionPagesFor(cues, style.caption);
    QCOMPARE(pages[1].cue.text, QStringLiteral("%1\ntoday fire").arg(fire));
    style.caption.emoji = drift::CaptionEmoji::Off;
    QCOMPARE(drift::captionPagesFor(cues, style.caption)[0].cue.words.size(), 2);

    cues[0].words[0].emoji = QStringLiteral("X");
    cues[0].words[0].locked = true;
    cues[0].words[2].role = 3;
    cues[0].words[2].locked = true;
    drift::applyCaptionEmphasis(cues, style, -1, -1, true);
    QCOMPARE(cues[0].words[0].emoji, QStringLiteral("X"));
    QCOMPARE(cues[0].words[2].role, 3);
    QCOMPARE(cues[0].words[3].emoji, fire);

    cues[0].words[3].role = 2;
    QList<drift::CueWord> edited = cues[0].words;
    edited[1].role = 4;
    drift::lockEditedCueWords(cues[0].words, edited);
    QVERIFY(edited[1].locked);
    QVERIFY(!edited[3].locked);

    drift::Project project;
    project.tracks().clear();
    project.tracks().append(drift::Track{.id = {}, .type = drift::TrackType::Subtitle, .clips = {}, .transitions = {}, .name = {}, .generatedBy = {}, .parentTrackId = {}, .spanEndTrackId = {}});
    drift::Clip clip;
    clip.type = drift::ClipType::Subtitle;
    clip.timelineDuration = drift::secondsToUs(10.0);
    cues[0].words[2].confidence = 0.75f;
    clip.subtitleCues = cues;
    project.tracks()[0].clips.append(clip);
    const auto parsed = drift::Project::fromJson(project.toJson());
    QVERIFY2(parsed.has_value(), parsed ? "" : qPrintable(parsed.error()));
    const drift::Project &loaded = *parsed;
    const QList<drift::CueWord> &back = loaded.tracks()[0].clips[0].subtitleCues[0].words;
    QVERIFY(back[0].locked && back[2].locked && !back[1].locked);
    QCOMPARE(back[2].confidence, 0.75f);
    QCOMPARE(back[0].confidence, -1.f);
    QCOMPARE(back, cues[0].words);
}

void CoreTest::subtitleCueWordsActiveIndex()
{
    drift::SubtitleCue cue{drift::secondsToUs(2.0), drift::secondsToUs(6.0), QStringLiteral("one two three"), {}, {}, {}, {}};
    cue.words = {{0, drift::secondsToUs(1.0), QStringLiteral("one"), -1, {}, false, {}},
                 {drift::secondsToUs(1.5), drift::secondsToUs(2.0), QStringLiteral("two"), -1, {}, false, {}},
                 {drift::secondsToUs(3.0), drift::secondsToUs(4.0), QStringLiteral("three"), -1, {}, false, {}}};
    QCOMPARE(drift::activeWordIndexAt(cue, drift::secondsToUs(1.0)), -1);
    QCOMPARE(drift::activeWordIndexAt(cue, drift::secondsToUs(2.5)), 0);
    QCOMPARE(drift::activeWordIndexAt(cue, drift::secondsToUs(3.2)), 0);
    QCOMPARE(drift::activeWordIndexAt(cue, drift::secondsToUs(3.6)), 1);
    QCOMPARE(drift::activeWordIndexAt(cue, drift::secondsToUs(5.5)), 2);

    drift::SubtitleCue legacy{cue.startUs, cue.endUs, cue.text, {}, {}, {}, {}};
    QCOMPARE(drift::activeWordIndexAt(legacy, drift::secondsToUs(2.0)),
             drift::activeWordIndexAt(cue.text, cue.startUs, cue.endUs, drift::secondsToUs(2.0)));
    QCOMPARE(drift::activeWordIndexAt(legacy, drift::secondsToUs(5.9)), 2);
}

void CoreTest::subtitleCueWordsRediffKeepsTimes()
{
    drift::SubtitleCue cue{0, drift::secondsToUs(4.0), QStringLiteral("the quick fox"), {}, {}, {}, {}};
    cue.words = {{0, drift::secondsToUs(1.0), QStringLiteral("the"), -1, {}, false, {}},
                 {drift::secondsToUs(1.0), drift::secondsToUs(3.0), QStringLiteral("quick"), -1, {}, false, {}},
                 {drift::secondsToUs(3.0), drift::secondsToUs(4.0), QStringLiteral("fox"), -1, {}, false, {}}};
    cue.words[1].role = 3;

    cue.text = QStringLiteral("the quick brown fox");
    drift::syncCueWords(cue);
    QCOMPARE(cue.words.size(), 4);
    QCOMPARE(cue.words[0], (drift::CueWord{0, drift::secondsToUs(1.0), QStringLiteral("the"), -1, {}, false, {}}));
    QCOMPARE(cue.words[1].role, 3);
    QCOMPARE(cue.words[1].endUs, drift::secondsToUs(3.0));
    QCOMPARE(cue.words[2].text, QStringLiteral("brown"));
    QCOMPARE(cue.words[2].startUs, drift::secondsToUs(3.0));
    QCOMPARE(cue.words[2].endUs, drift::secondsToUs(3.0));
    QCOMPARE(cue.words[3].startUs, drift::secondsToUs(3.0));
    QCOMPARE(cue.words[3].endUs, drift::secondsToUs(4.0));

    cue.text = QStringLiteral("a quick fox jumps");
    drift::syncCueWords(cue);
    QCOMPARE(cue.words.size(), 4);
    QCOMPARE(cue.words[0].text, QStringLiteral("a"));
    QCOMPARE(cue.words[0].startUs, 0);
    QCOMPARE(cue.words[1].text, QStringLiteral("quick"));
    QCOMPARE(cue.words[1].startUs, drift::secondsToUs(1.0));
    QCOMPARE(cue.words[3].text, QStringLiteral("jumps"));
    QCOMPARE(cue.words[3].endUs, drift::secondsToUs(4.0));
    QVERIFY(cue.words[0].endUs <= cue.words[1].startUs);
    QVERIFY(cue.words[3].startUs >= cue.words[2].endUs);

    drift::SubtitleCue legacy{0, drift::secondsToUs(1.0), QStringLiteral("x"), {}, {}, {}, {}};
    drift::syncCueWords(legacy);
    QVERIFY(legacy.words.isEmpty());
}

void CoreTest::subtitleCueWordsFollowEdits()
{
    drift::SubtitleCue cue{drift::secondsToUs(10.0), drift::secondsToUs(14.0), QStringLiteral("a b"), {}, {}, {}, {}};
    cue.words = {{0, drift::secondsToUs(2.0), QStringLiteral("a"), -1, {}, false, {}},
                 {drift::secondsToUs(2.0), drift::secondsToUs(4.0), QStringLiteral("b"), -1, {}, false, {}}};

    QList<drift::SubtitleCue> cues{cue};
    drift::shiftCues(cues, {0}, drift::secondsToUs(1.0), drift::SubtitleEdges::Both);
    QCOMPARE(cues[0].words, cue.words);

    cues = {cue};
    drift::shiftCues(cues, {0}, drift::secondsToUs(1.0), drift::SubtitleEdges::Start);
    QCOMPARE(cues[0].startUs, drift::secondsToUs(11.0));
    QCOMPARE(cues[0].words[1].startUs, drift::secondsToUs(1.0));
    QCOMPARE(cues[0].words[0].endUs, drift::secondsToUs(1.0));

    cues = {cue};
    drift::scaleCues(cues, {0}, 2.0, 0);
    QCOMPARE(cues[0].words[0].endUs, drift::secondsToUs(4.0));
    QCOMPARE(cues[0].words[1].endUs, drift::secondsToUs(8.0));

    drift::Clip head;
    head.id = QStringLiteral("c");
    head.type = drift::ClipType::Subtitle;
    head.timelineStart = 0;
    head.timelineDuration = drift::secondsToUs(20.0);
    head.srcOut = head.timelineDuration;
    head.subtitleCues = {cue};
    drift::Clip tail;
    QVERIFY(drift::splitClipAtOffset(head, tail, drift::secondsToUs(12.0)));
    QCOMPARE(head.subtitleCues.size(), 1);
    QCOMPARE(head.subtitleCues[0].text, QStringLiteral("a"));
    QCOMPARE(head.subtitleCues[0].words.size(), 1);
    QCOMPARE(head.subtitleCues[0].words[0].endUs, drift::secondsToUs(2.0));
    QCOMPARE(tail.subtitleCues.size(), 1);
    QCOMPARE(tail.subtitleCues[0].text, QStringLiteral("b"));
    QCOMPARE(tail.subtitleCues[0].startUs, 0);
    QCOMPARE(tail.subtitleCues[0].words[0].startUs, 0);
    QCOMPARE(tail.subtitleCues[0].words[0].endUs, drift::secondsToUs(2.0));

    drift::Clip other = tail;
    other.timelineStart = drift::secondsToUs(30.0);
    const drift::Clip merged = drift::mergeSubtitleClips({tail, other});
    QCOMPARE(merged.subtitleCues.size(), 2);
    QCOMPARE(merged.subtitleCues[1].startUs, other.timelineStart - tail.timelineStart);
    QCOMPARE(merged.subtitleCues[1].words[0].endUs, drift::secondsToUs(2.0));
}

void CoreTest::subtitleCueWordsFromVttTimestamps()
{
    const QString vtt = QStringLiteral(
        "WEBVTT\n\n00:00:01.000 --> 00:00:03.000\nHello <00:00:01.500>big <00:00:02.250>world\n\n"
        "00:00:04.000 --> 00:00:05.000\nPlain\n");
    QList<drift::SubtitleCue> cues;
    QVERIFY(drift::parseVtt(vtt, &cues).has_value());
    QCOMPARE(cues[0].text, QStringLiteral("Hello big world"));
    QCOMPARE(cues[0].words.size(), 3);
    QCOMPARE(cues[0].words[0].startUs, 0);
    QCOMPARE(cues[0].words[0].endUs, drift::secondsToUs(0.5));
    QCOMPARE(cues[0].words[1].startUs, drift::secondsToUs(0.5));
    QCOMPARE(cues[0].words[2].startUs, drift::secondsToUs(1.25));
    QCOMPARE(cues[0].words[2].endUs, drift::secondsToUs(2.0));
    QVERIFY(cues[1].words.isEmpty());
    QVERIFY(!drift::writeVtt(cues).contains(QLatin1Char('<')));
}

void CoreTest::subtitleCueLookup()
{
    QList<drift::SubtitleCue> cues;
    cues.append({drift::secondsToUs(1.0), drift::secondsToUs(3.0), QStringLiteral("A"), {}, {}, {}, {}});
    cues.append({drift::secondsToUs(4.0), drift::secondsToUs(6.0), QStringLiteral("B"), {}, {}, {}, {}});

    const drift::SubtitleCue *active =
        drift::activeSubtitleCueAt(cues, drift::secondsToUs(2.5));
    QVERIFY(active);
    QCOMPARE(active->text, QStringLiteral("A"));
    QVERIFY(!drift::activeSubtitleCueAt(cues, drift::secondsToUs(3.5)));
    QCOMPARE(drift::subtitleCueIndexAt(cues, drift::secondsToUs(5.0)), 1);
}

void CoreTest::subtitleCuePacking()
{
    // One long Whisper segment should become several ~42-char single-line cues.
    QList<drift::SubtitleCue> input;
    input.append({drift::secondsToUs(0.0), drift::secondsToUs(10.0),
                  QStringLiteral("Hello everyone welcome to the show today we will talk about "
                                 "video editing and automatic subtitles."), {}, {}, {}, {}});

    const QList<drift::SubtitleCue> packed = drift::packSubtitleCues(input, 42, 1);
    QVERIFY(packed.size() >= 2);
    for (const drift::SubtitleCue &cue : packed) {
        // A single oversize token may exceed the width; otherwise stay within 42.
        QVERIFY(cue.text.size() <= 42 || !cue.text.contains(QLatin1Char(' ')));
        QVERIFY(cue.endUs > cue.startUs);
        QVERIFY(!cue.text.contains(QLatin1Char('\n')));
    }
    QCOMPARE(packed.first().startUs, drift::secondsToUs(0.0));
    QCOMPARE(packed.last().endUs, drift::secondsToUs(10.0));

    // Short cues under the limit stay as a single cue.
    QList<drift::SubtitleCue> shortInput;
    shortInput.append(
        {drift::secondsToUs(1.0), drift::secondsToUs(2.0), QStringLiteral("Hi there"), {}, {}, {}, {}});
    const QList<drift::SubtitleCue> shortPacked = drift::packSubtitleCues(shortInput, 42, 1);
    QCOMPARE(shortPacked.size(), 1);
    QCOMPARE(shortPacked.first().text, QStringLiteral("Hi there"));

    // A word cap splits further than the width alone would, and keeps the segment's outer edges.
    const QList<drift::SubtitleCue> capped = drift::packSubtitleCues(input, 42, 1, 2);
    QVERIFY(capped.size() > packed.size());
    for (const drift::SubtitleCue &cue : capped) {
        QCOMPARE(cue.text.split(QLatin1Char(' '), Qt::SkipEmptyParts).size() <= 2, true);
        QVERIFY(cue.endUs > cue.startUs);
    }
    QCOMPARE(capped.first().startUs, drift::secondsToUs(0.0));
    QCOMPARE(capped.last().endUs, drift::secondsToUs(10.0));

    // A cap of 0 is the recommended packing, unchanged.
    const QList<drift::SubtitleCue> uncapped = drift::packSubtitleCues(input, 42, 1, 0);
    QCOMPARE(uncapped.size(), packed.size());
}

namespace {

QList<drift::SubtitleCue>
timedCues(std::initializer_list<std::pair<drift::TimeUs, drift::TimeUs>> spans)
{
    QList<drift::SubtitleCue> cues;
    for (const auto &span : spans)
        cues.append({span.first, span.second, QStringLiteral("x"), {}, {}, {}, {}});
    return cues;
}
} // namespace

void CoreTest::subtitleShiftEdges()
{
    // Both edges move together.
    QList<drift::SubtitleCue> cues = timedCues({{1000000, 2000000}, {3000000, 4000000}});
    QCOMPARE(drift::shiftCues(cues, {0, 1}, 500000), 2);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(1500000));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(2500000));
    QCOMPARE(cues.at(1).startUs, drift::TimeUs(3500000));

    // A negative shift past zero pins the start at 0 and keeps the duration.
    cues = timedCues({{500000, 1500000}, {3000000, 4000000}});
    QCOMPARE(drift::shiftCues(cues, {0, 1}, -1000000), 2);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(0));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(1000000));
    QCOMPARE(cues.at(1).startUs, drift::TimeUs(2000000));

    // Start-only: the end stays put, and the start cannot reach the end.
    cues = timedCues({{1000000, 2000000}});
    QCOMPARE(drift::shiftCues(cues, {0}, 1500000, drift::SubtitleEdges::Start), 1);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(2000000 - drift::kUsPerMs));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(2000000));
    QCOMPARE(drift::shiftCues(cues, {0}, -5000000, drift::SubtitleEdges::Start), 1);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(0));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(2000000));

    // End-only: the end cannot drop below start plus 1 ms.
    cues = timedCues({{1000000, 2000000}});
    QCOMPARE(drift::shiftCues(cues, {0}, -1500000, drift::SubtitleEdges::End), 1);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(1000000));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(1000000 + drift::kUsPerMs));
    QCOMPARE(drift::shiftCues(cues, {0}, 1000000, drift::SubtitleEdges::End), 1);
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(2000000 + drift::kUsPerMs));

    // Cues outside idx move only as neighbours: untouched but never edited.
    cues = timedCues({{0, 1000000}, {2000000, 3000000}});
    QCOMPARE(drift::shiftCues(cues, {1}, 1000000), 1);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(0));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(1000000));
    QCOMPARE(cues.at(1).startUs, drift::TimeUs(3000000));

    // Zero-delta shift changes nothing.
    QCOMPARE(drift::shiftCues(cues, {0, 1}, 0), 0);
}

void CoreTest::subtitleLinearResyncAndScale()
{
    // Doubling: t -> 2t.
    QList<drift::SubtitleCue> cues = timedCues({{1000000, 2000000}, {3000000, 4000000}});
    QCOMPARE(drift::linearResync(cues, {0, 1}, {0, 0}, {10000000, 20000000}), 2);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(2000000));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(4000000));
    QCOMPARE(cues.at(1).startUs, drift::TimeUs(6000000));
    QCOMPARE(cues.at(1).endUs, drift::TimeUs(8000000));

    // Equal source points fall back to a pure offset of a.to - a.from.
    cues = timedCues({{1000000, 2000000}});
    QCOMPARE(drift::linearResync(cues, {0}, {1000000, 3000000}, {1000000, 5000000}), 1);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(3000000));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(4000000));

    // Results below zero clamp to 0 and keep the 1 ms minimum duration.
    cues = timedCues({{1000000, 2000000}});
    QCOMPARE(drift::linearResync(cues, {0}, {2000000, 0}, {4000000, 2000000}), 1);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(0));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(drift::kUsPerMs));

    // 25 fps -> 23.976 fps: factor = 25 / 23.976.
    cues = timedCues({{10000000, 12000000}});
    QCOMPARE(drift::scaleCues(cues, {0}, 25.0 / 23.976), 1);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(10427094));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(12512513));

    // Origin is the fixed point; a non-positive factor is rejected.
    cues = timedCues({{1000000, 2000000}, {2000000, 3000000}});
    QCOMPARE(drift::scaleCues(cues, {0, 1}, 2.0, 1000000), 2);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(1000000));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(3000000));
    QCOMPARE(cues.at(1).startUs, drift::TimeUs(3000000));
    QCOMPARE(cues.at(1).endUs, drift::TimeUs(5000000));
    QCOMPARE(drift::scaleCues(cues, {0, 1}, 0.0), 0);
    QCOMPARE(drift::scaleCues(cues, {0, 1}, -2.0), 0);
    QCOMPARE(cues.at(1).endUs, drift::TimeUs(5000000));
}

void CoreTest::subtitleBridgeAndMinGap()
{
    // Gap of 1 s closed to 0.2 s; the 0.8 s removed splits 50/50.
    QList<drift::SubtitleCue> cues = timedCues({{0, 2000000}, {3000000, 5000000}});
    QCOMPARE(drift::bridgeGaps(cues, {0, 1}, 2000000, 200000, 0.5), 2);
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(2400000));
    QCOMPARE(cues.at(1).startUs, drift::TimeUs(2600000));
    QCOMPARE(cues.at(1).endUs, drift::TimeUs(5000000));

    // Next cue outside idx: the previous cue takes the whole removed amount.
    cues = timedCues({{0, 2000000}, {3000000, 5000000}});
    QCOMPARE(drift::bridgeGaps(cues, {0}, 2000000, 200000, 0.5), 1);
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(2800000));
    QCOMPARE(cues.at(1).startUs, drift::TimeUs(3000000));

    // Gaps at or above maxGap are left alone.
    cues = timedCues({{0, 2000000}, {5000000, 6000000}});
    QCOMPARE(drift::bridgeGaps(cues, {0}, 2000000, 200000, 0.5), 0);

    // Overlap: enforceMinGap pulls the previous end back to leave minGap.
    cues = timedCues({{0, 5000000}, {4000000, 8000000}});
    QCOMPARE(drift::enforceMinGap(cues, {0, 1}, 500000), 1);
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(3500000));
    QCOMPARE(cues.at(1).endUs, drift::TimeUs(8000000));

    // Cues outside idx are not pulled back.
    cues = timedCues({{0, 5000000}, {4000000, 8000000}});
    QCOMPARE(drift::enforceMinGap(cues, {1}, 500000), 0);
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(5000000));
}

void CoreTest::subtitleLeadInOutAndDurations()
{
    // Lead-in wins a shared gap: B's lead-in takes it all, A's lead-out stops at B's new start.
    QList<drift::SubtitleCue> cues = timedCues({{1000000, 2000000}, {2500000, 4000000}});
    QCOMPARE(drift::addLeadInOut(cues, {0, 1}, 600000, 600000), 2);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(400000));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(2000000));
    QCOMPARE(cues.at(1).startUs, drift::TimeUs(2000000));
    QCOMPARE(cues.at(1).endUs, drift::TimeUs(4600000));

    // A wider gap gives both edges room without touching.
    cues = timedCues({{1000000, 2000000}, {3000000, 4000000}});
    QCOMPARE(drift::addLeadInOut(cues, {0, 1}, 600000, 600000), 2);
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(2400000));
    QCOMPARE(cues.at(1).startUs, drift::TimeUs(2400000));

    // Lead-in never goes below 0.
    cues = timedCues({{200000, 1000000}});
    QCOMPARE(drift::addLeadInOut(cues, {0}, 500000, 0), 1);
    QCOMPARE(cues.at(0).startUs, drift::TimeUs(0));
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(1000000));

    // Min duration: end is limited by the next cue's start.
    cues = timedCues({{0, 1000000}, {1500000, 3000000}});
    QCOMPARE(drift::clampDurations(cues, {0}, 2000000, 0), 1);
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(1500000));
    QCOMPARE(cues.at(1).endUs, drift::TimeUs(3000000));

    // Min duration without a next cue extends fully.
    cues = timedCues({{0, 1000000}});
    QCOMPARE(drift::clampDurations(cues, {0}, 2000000, 0), 1);
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(2000000));

    // Max duration trims the end; durations inside the bounds are left alone.
    cues = timedCues({{0, 10000000}, {12000000, 13000000}});
    QCOMPARE(drift::clampDurations(cues, {0, 1}, 0, 4000000), 1);
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(4000000));
    QCOMPARE(cues.at(1).endUs, drift::TimeUs(13000000));

    // Overlap: the previous end moves to the next start.
    cues = timedCues({{0, 5000000}, {4000000, 8000000}});
    QCOMPARE(drift::fixOverlaps(cues, {0, 1}), 1);
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(4000000));

    // Overlap that would leave under 1 ms keeps the 1 ms minimum and stays overlapped.
    cues = timedCues({{2000000, 5000000}, {2000500, 6000000}});
    QCOMPARE(drift::fixOverlaps(cues, {0}), 1);
    QCOMPARE(cues.at(0).endUs, drift::TimeUs(2000000 + drift::kUsPerMs));
    QCOMPARE(cues.at(1).startUs, drift::TimeUs(2000500));
}

void CoreTest::subtitleScopeIndexList()
{
    QList<drift::SubtitleCue> cues;
    for (int s = 0; s < 5; ++s)
        cues.append({drift::secondsToUs(s), drift::secondsToUs(s + 0.5), QStringLiteral("x"), {}, {}, {}, {}});

    QCOMPARE(drift::subtitleScopeIndices(cues, 0, {}, 0), QList<int>({0, 1, 2, 3, 4}));
    QCOMPARE(drift::subtitleScopeIndices(cues, 1, {4, 1, 1, 9, -1}, 0), QList<int>({1, 4}));
    QCOMPARE(drift::subtitleScopeIndices(cues, 2, {}, drift::secondsToUs(2.0)),
             QList<int>({2, 3, 4}));
}

void CoreTest::srtRoundTrip()
{
    QList<drift::SubtitleCue> cues;
    cues.append({drift::secondsToUs(1.0), drift::secondsToUs(4.0), QStringLiteral("Hello"), {}, {}, {}, {}});
    cues.append({drift::secondsToUs(65.5), drift::secondsToUs(70.25),
                 QStringLiteral("Line one\nLine two"), {}, {}, {}, {}});

    const QString srt = drift::writeSrt(cues);
    QVERIFY(srt.contains(QStringLiteral("00:00:01,000 --> 00:00:04,000")));
    QVERIFY(srt.contains(QStringLiteral("00:01:05,500 --> 00:01:10,250")));
    QVERIFY(srt.contains(QStringLiteral("Line one\nLine two")));

    QList<drift::SubtitleCue> loaded;
    const auto parsedSrt = drift::parseSrt(srt, &loaded);
    QVERIFY2(parsedSrt.has_value(), parsedSrt ? "" : qPrintable(parsedSrt.error()));
    QCOMPARE(loaded.size(), 2);
    QCOMPARE(loaded[0].text, QStringLiteral("Hello"));
    QCOMPARE(loaded[0].startUs, drift::secondsToUs(1.0));
    QCOMPARE(loaded[0].endUs, drift::secondsToUs(4.0));
    QCOMPARE(loaded[1].text, QStringLiteral("Line one\nLine two"));
    QCOMPARE(loaded[1].startUs, drift::secondsToUs(65.5));
    QCOMPARE(loaded[1].endUs, drift::secondsToUs(70.25));
}

void CoreTest::srtParseEdgeCases()
{
    // Dot milliseconds (common non-strict variant) and UTF-8 BOM.
    const QString srt = QStringLiteral("\uFEFF1\n00:00:00.500 --> 00:00:02.000\nCafé\n");
    QList<drift::SubtitleCue> cues;
    QVERIFY(drift::parseSrt(srt, &cues).has_value());
    QCOMPARE(cues.size(), 1);
    QCOMPARE(cues[0].text, QStringLiteral("Café"));
    QCOMPARE(cues[0].startUs, drift::secondsToUs(0.5));
    QCOMPARE(cues[0].endUs, drift::secondsToUs(2.0));

    const auto emptySrt = drift::parseSrt(QString(), &cues);
    QVERIFY(!emptySrt.has_value());
    QVERIFY(!emptySrt.error().isEmpty());
}

void CoreTest::srtDetailedKeepsValidBlocks()
{
    const QString srt = QStringLiteral(
        "1\r\n00:00:02,000 --> 00:00:03,000\r\nSecond\r\n\r\n"
        "\r\n"
        "2\n00:00:00.500 --> 00:00:01.000\nFirst\n\n"
        "3\n00:00:05,000 --> nope\nBroken\n\n"
        "4\n00:00:06,000 --> 00:00:07,000\nLast\n");
    const drift::SubtitleParseResult result = drift::parseSrtDetailed(srt);

    QCOMPARE(result.cues.size(), 3);
    QCOMPARE(result.cues[0].text, QStringLiteral("First"));
    QCOMPARE(result.cues[0].startUs, drift::secondsToUs(0.5));
    QCOMPARE(result.cues[1].text, QStringLiteral("Second"));
    QCOMPARE(result.cues[1].startUs, drift::secondsToUs(2.0));
    QCOMPARE(result.cues[2].text, QStringLiteral("Last"));
    QCOMPARE(result.cues[2].startUs, drift::secondsToUs(6.0));

    QCOMPARE(result.errors.size(), 1);
    QCOMPARE(result.errors[0].line, 10);
}

void CoreTest::srtDetailedEndBeforeStartError()
{
    const QString srt = QStringLiteral("1\n00:00:05,000 --> 00:00:04,000\nBackwards\n");
    const drift::SubtitleParseResult result = drift::parseSrtDetailed(srt);

    QVERIFY(result.cues.isEmpty());
    QCOMPARE(result.errors.size(), 1);
    QCOMPARE(result.errors[0].line, 1);
    QVERIFY(!result.errors[0].message.isEmpty());
}

void CoreTest::vttRoundTrip()
{
    QList<drift::SubtitleCue> cues;
    cues.append({drift::secondsToUs(1.0), drift::secondsToUs(4.0), QStringLiteral("Hello"), {}, {}, {}, {}});
    cues.append({drift::secondsToUs(65.5), drift::secondsToUs(70.25),
                 QStringLiteral("Line one\nLine two"), {}, {}, {}, {}});

    const QString vtt = drift::writeVtt(cues);
    QVERIFY(vtt.startsWith(QStringLiteral("WEBVTT\n\n")));
    QVERIFY(vtt.contains(QStringLiteral("00:00:01.000 --> 00:00:04.000\nHello\n\n")));
    QVERIFY(vtt.contains(QStringLiteral("00:01:05.500 --> 00:01:10.250")));

    QList<drift::SubtitleCue> loaded;
    const auto parsedVtt = drift::parseVtt(vtt, &loaded);
    QVERIFY2(parsedVtt.has_value(), parsedVtt ? "" : qPrintable(parsedVtt.error()));
    QCOMPARE(loaded.size(), 2);
    QCOMPARE(loaded[0].text, QStringLiteral("Hello"));
    QCOMPARE(loaded[0].startUs, drift::secondsToUs(1.0));
    QCOMPARE(loaded[0].endUs, drift::secondsToUs(4.0));
    QCOMPARE(loaded[1].text, QStringLiteral("Line one\nLine two"));
    QCOMPARE(loaded[1].startUs, drift::secondsToUs(65.5));
    QCOMPARE(loaded[1].endUs, drift::secondsToUs(70.25));
}

void CoreTest::vttParseFeatures()
{
    const QString vtt = QStringLiteral(
        "\uFEFFWEBVTT - Test file\r\nKind: captions\r\n\r\n"
        "NOTE This block is ignored\n00:00:09.000 --> 00:00:10.000\n\n"
        "STYLE\n::cue { color: yellow }\n\n"
        "REGION\nid:fred\n\n"
        "intro\n00:01.000 --> 00:03.500 align:start line:90%\nHi there\n\n"
        "00:01:00.000 --> 00:01:02.000\nLater\n");
    QList<drift::SubtitleCue> cues;
    QVERIFY(drift::parseVtt(vtt, &cues).has_value());
    QCOMPARE(cues.size(), 2);
    QCOMPARE(cues[0].text, QStringLiteral("Hi there"));
    QCOMPARE(cues[0].startUs, drift::secondsToUs(1.0));
    QCOMPARE(cues[0].endUs, drift::secondsToUs(3.5));
    QCOMPARE(cues[1].text, QStringLiteral("Later"));
    QCOMPARE(cues[1].startUs, drift::secondsToUs(60.0));
    QCOMPARE(cues[1].endUs, drift::secondsToUs(62.0));
}

void CoreTest::vttUnrepresentableTimestampError()
{
    // One overflows the conversion to microseconds, the other does not even fit 64 bits.
    for (const char *hours : {"8888888888888888", "99999999999999999999"}) {
        const QString vtt = QStringLiteral("WEBVTT\n\n00:00:01.000 --> %1:00:00.000\nToo far\n")
                                .arg(QLatin1String(hours));
        const drift::SubtitleParseResult result = drift::parseVttDetailed(vtt);
        QVERIFY(result.cues.isEmpty());
        QCOMPARE(result.errors.size(), 1);
    }
}

void CoreTest::vttMissingHeaderError()
{
    const QString vtt = QStringLiteral("00:00:01.000 --> 00:00:02.000\nNo header\n");

    const drift::SubtitleParseResult result = drift::parseVttDetailed(vtt);
    QCOMPARE(result.cues.size(), 1);
    QCOMPARE(result.cues[0].text, QStringLiteral("No header"));
    QCOMPARE(result.errors.size(), 1);
    QCOMPARE(result.errors[0].line, 1);

    QList<drift::SubtitleCue> cues;
    const auto badVtt = drift::parseVtt(vtt, &cues);
    QVERIFY(!badVtt.has_value());
    QVERIFY(!badVtt.error().isEmpty());
}

void CoreTest::subtitleCueWordsFromTranscript()
{
    const auto t = sampleTranscript();
    const auto single = drift::cuesFromTranscript(*t, 0, drift::secondsToUs(10), 42, 1, 1);
    QCOMPARE(single[0].words.size(), 1);
    QCOMPARE(single[0].words[0].startUs, 0);
    QCOMPARE(single[0].words[0].endUs, single[0].endUs - single[0].startUs);

    const auto packed = drift::cuesFromTranscript(*t, 0, drift::secondsToUs(10), 42, 1, 0);
    QVERIFY(!packed.isEmpty());
    for (const drift::SubtitleCue &cue : packed) {
        QCOMPARE(cue.words.size(), cue.text.split(QLatin1Char(' '), Qt::SkipEmptyParts).size());
        QCOMPARE(drift::cueWordsText(cue.words), cue.text);
        QCOMPARE(cue.words.first().startUs, 0);
        QCOMPARE(cue.words.last().endUs, cue.endUs - cue.startUs);
        for (int i = 1; i < cue.words.size(); ++i)
            QVERIFY(cue.words[i].startUs >= cue.words[i - 1].endUs);
    }
    const drift::SubtitleCue &first = packed.first();
    QCOMPARE(first.startUs, drift::secondsToUs(0.5));
    QCOMPARE(first.words[0].text, QStringLiteral("Hello"));
    QCOMPARE(first.words[0].endUs, drift::secondsToUs(0.3));
}

// A subtitle clip's generated "Subtitles (N)" follows its cue count; a name someone chose stays.
void CoreTest::subtitleNamesFollowCuesOnlyWhenGenerated()
{
    QList<drift::SubtitleCue> cues{{0, 1000, QStringLiteral("a"), {}, {}, {}, {}}, {1000, 2000, QStringLiteral("b"), {}, {}, {}, {}}};
    QVERIFY(drift::isGeneratedSubtitleClipName(QString()));
    QVERIFY(drift::isGeneratedSubtitleClipName(QStringLiteral("Subtitles")));
    QVERIFY(drift::isGeneratedSubtitleClipName(QStringLiteral("Subtitles (12)")));
    QVERIFY(!drift::isGeneratedSubtitleClipName(QStringLiteral("VO script")));
    QVERIFY(!drift::isGeneratedSubtitleClipName(QStringLiteral("Subtitles (draft)")));
    // Only the exact form the generator makes counts as generated.
    for (const char *chosen : {"Subtitles (-1)", "Subtitles (+2)", "Subtitles (002)", "Subtitles (0)",
                               "Subtitles ( 2)", "Subtitles (2) ", "Subtitles ()"})
        QVERIFY2(!drift::isGeneratedSubtitleClipName(QString::fromLatin1(chosen)), chosen);

    // Through the real operations: a chosen name on the second clip survives a merge, and both
    // halves of a split keep it.
    drift::Clip first;
    first.type = drift::ClipType::Subtitle;
    first.timelineDuration = drift::secondsToUs(2.0);
    first.srcOut = first.timelineDuration;
    first.subtitleCues = {drift::SubtitleCue{0, drift::secondsToUs(1.0), QStringLiteral("one"), {}, {}, {}, {}}};
    first.name = drift::subtitleClipName(first.subtitleCues);
    drift::Clip second = first;
    second.timelineStart = drift::secondsToUs(2.0);
    second.name = QStringLiteral("VO script");
    drift::Clip merged = drift::mergeSubtitleClips({first, second});
    QCOMPARE(merged.name, QStringLiteral("VO script"));
    drift::Clip head = merged;
    drift::Clip tail;
    QVERIFY(drift::splitClipAtOffset(head, tail, drift::secondsToUs(2.0)));
    QCOMPARE(head.name, QStringLiteral("VO script"));
    QCOMPARE(tail.name, QStringLiteral("VO script"));

    QString name = QStringLiteral("Subtitles (5)");
    drift::refreshSubtitleClipName(name, cues);
    QCOMPARE(name, QStringLiteral("Subtitles (2)"));
    name = QStringLiteral("VO script");
    drift::refreshSubtitleClipName(name, cues);
    QCOMPARE(name, QStringLiteral("VO script"));
}
