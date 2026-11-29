#include "app/editor/sessions/CaptionStyleController.h"

#include "app/editor/AppController.h"
#include "core/text/CaptionEmphasis.h"
#include "core/text/TextPresetStore.h"

#include <algorithm>

namespace {

struct Chip
{
    const char *id;
    const char *label;
};

constexpr Chip kChips[] = {
    {"all", QT_TRANSLATE_NOOP("CaptionStyleController", "All")},
    {"trending", QT_TRANSLATE_NOOP("CaptionStyleController", "Trending")},
    {"word-pop", QT_TRANSLATE_NOOP("CaptionStyleController", "Word pop")},
    {"karaoke", QT_TRANSLATE_NOOP("CaptionStyleController", "Karaoke")},
    {"box", QT_TRANSLATE_NOOP("CaptionStyleController", "Box / Pill")},
    {"minimal", QT_TRANSLATE_NOOP("CaptionStyleController", "Minimal")},
    {"emoji", QT_TRANSLATE_NOOP("CaptionStyleController", "Emoji")},
    {"cinematic", QT_TRANSLATE_NOOP("CaptionStyleController", "Cinematic")},
    {"mine", QT_TRANSLATE_NOOP("CaptionStyleController", "Mine")},
    {"addons", QT_TRANSLATE_NOOP("CaptionStyleController", "Addons")},
};

QVariantMap cell(const drift::TextPreset &p)
{
    const bool animated = p.style.accent.rule == drift::WordAccentRule::Karaoke
                          || p.style.caption.chunking == drift::CaptionChunking::Accumulate
                          || p.style.caption.chunking == drift::CaptionChunking::SingleWord
                          || p.style.hasFragmentAnimation();
    return {
        {QStringLiteral("id"), p.id},
        {QStringLiteral("label"), p.label},
        {QStringLiteral("sampleText"), p.sampleText},
        {QStringLiteral("tags"), p.tags},
        {QStringLiteral("builtIn"), p.builtIn},
        {QStringLiteral("fromAddon"), p.fromAddon},
        {QStringLiteral("animated"), animated},
    };
}

drift::WordRoleStyle &roleAt(drift::TextStyle &style, int role)
{
    while (style.roles.size() < drift::kWordRoleCount)
        style.roles.append(drift::textRoleStyle(style, style.roles.size()));
    return style.roles[role];
}

void setRoleColor(drift::TextStyle &style, int role, const QString &color)
{
    drift::WordRoleStyle &r = roleAt(style, role);
    r.colorEnabled = QColor::isValidColorName(color);
    if (r.colorEnabled)
        r.color = QColor(color);
}

QString colorOf(const drift::WordRoleStyle &r)
{
    return r.colorEnabled ? r.color.name(QColor::HexArgb) : QString();
}

} // namespace

CaptionStyleController::CaptionStyleController(AppController *app, QObject *parent)
    : QObject(parent)
    , m_app(app)
{
}

drift::Clip *CaptionStyleController::subtitleClip(int track, int clip) const
{
    if (track < 0 || track >= m_app->m_project.tracks().size())
        return nullptr;
    drift::Track &t = m_app->m_project.tracks()[track];
    if (clip < 0 || clip >= t.clips.size() || t.clips.at(clip).type != drift::ClipType::Subtitle)
        return nullptr;
    return &t.clips[clip];
}

QVariantList CaptionStyleController::chips() const
{
    QVariantList out;
    for (const Chip &chip : kChips) {
        out.append(QVariantMap{{QStringLiteral("id"), QLatin1String(chip.id)},
                               {QStringLiteral("label"), tr(chip.label)}});
    }
    return out;
}

QVariantList CaptionStyleController::styles(const QString &chip, const QString &search) const
{
    QList<drift::TextPreset> pool;
    if (chip == QLatin1String("mine")) {
        pool = drift::TextPresetStore::instance().presets();
    } else {
        for (const drift::TextPreset &p : drift::textPresets()) {
            if (!drift::textPresetIsCaption(p))
                continue;
            if (chip == QLatin1String("addons") ? !p.fromAddon
                : (chip != QLatin1String("all") && !p.tags.contains(chip)))
                continue;
            pool.append(p);
        }
        if (chip == QLatin1String("all"))
            pool += drift::TextPresetStore::instance().presets();
    }
    const QString needle = search.trimmed();
    QVariantList out;
    for (const drift::TextPreset &p : pool) {
        if (needle.isEmpty() || p.label.contains(needle, Qt::CaseInsensitive)
            || p.tags.join(QLatin1Char(' ')).contains(needle, Qt::CaseInsensitive))
            out.append(cell(p));
    }
    return out;
}

QString CaptionStyleController::appliedStyleId(int track, int clip) const
{
    const drift::Clip *c = subtitleClip(track, clip);
    return c ? c->textStyle.packId : QString();
}

bool CaptionStyleController::applyStyle(int track, int clip, const QString &styleId)
{
    endPreview();
    if (!subtitleClip(track, clip))
        return false;
    const QString id = styleId.isEmpty() ? QStringLiteral("subtitle") : styleId;
    if (!drift::textStyleForPresetId(id))
        return false;
    m_app->applyTextPreset(track, clip, id);
    emit appliedChanged();
    return true;
}

void CaptionStyleController::previewStyle(int track, int clip, const QString &styleId)
{
    drift::Clip *c = subtitleClip(track, clip);
    const std::optional<drift::TextStyle> preset =
        drift::textStyleForPresetId(styleId.isEmpty() ? QStringLiteral("subtitle") : styleId);
    if (!c || !preset)
        return;
    if (m_previewClipId != c->id) {
        endPreview();
        m_previewClipId = c->id;
        m_previewBackup = c->textStyle;
    }
    drift::TextStyle next = *preset;
    next.packId = styleId;
    next.scroll = m_previewBackup.scroll;
    next.scrollEnterOffscreen = m_previewBackup.scrollEnterOffscreen;
    next.scrollExitOffscreen = m_previewBackup.scrollExitOffscreen;
    c->textStyle = next;
    m_app->emitPreviewEdit(track, clip, {QStringLiteral("style.*")});
}

void CaptionStyleController::endPreview()
{
    if (m_previewClipId.isEmpty())
        return;
    const QString id = m_previewClipId;
    m_previewClipId.clear();
    for (int t = 0; t < m_app->m_project.tracks().size(); ++t) {
        drift::Track &track = m_app->m_project.tracks()[t];
        for (int i = 0; i < track.clips.size(); ++i) {
            if (track.clips.at(i).id == id) {
                track.clips[i].textStyle = m_previewBackup;
                m_app->emitPreviewEdit(t, i, {QStringLiteral("style.*")});
                return;
            }
        }
    }
}

int CaptionStyleController::applyToCues(int track, int clip, const QVariantList &cues, const QString &styleId)
{
    const drift::Clip *c = subtitleClip(track, clip);
    if (!c || (!styleId.isEmpty() && !drift::textPresetForId(styleId)))
        return 0;
    QList<drift::SubtitleCue> list = c->subtitleCues;
    int changed = 0;
    for (const QVariant &v : cues) {
        const int i = v.toInt();
        if (i < 0 || i >= list.size())
            continue;
        list[i].styleId = styleId;
        list[i].styleOverride = {};
        ++changed;
    }
    if (changed > 0)
        m_app->commitSubtitleCues(track, clip, list, tr("Set caption style"));
    return changed;
}

int CaptionStyleController::runEmphasis(int track, int clip, int fromCue, int toCue, bool emoji)
{
    const drift::Clip *c = subtitleClip(track, clip);
    if (!c)
        return 0;
    QList<drift::SubtitleCue> list = c->subtitleCues;
    const int changed = drift::applyCaptionEmphasis(list, c->textStyle, fromCue, toCue, emoji);
    if (changed > 0)
        m_app->commitSubtitleCues(track, clip, list, tr("Emphasise captions"));
    return changed;
}

QVariantMap CaptionStyleController::customization(int track, int clip) const
{
    const drift::Clip *c = subtitleClip(track, clip);
    if (!c)
        return {};
    const drift::TextStyle &s = c->textStyle;
    const drift::WordRoleStyle active = drift::textRoleStyle(s, drift::kRoleActive);
    return {
        {QStringLiteral("textColor"), s.primaryColor().name(QColor::HexArgb)},
        {QStringLiteral("activeColor"), colorOf(active)},
        {QStringLiteral("activeBgEnabled"), active.highlight.enabled},
        {QStringLiteral("activeBg"), active.highlight.color.name(QColor::HexArgb)},
        {QStringLiteral("emphasis1"), colorOf(drift::textRoleStyle(s, 2))},
        {QStringLiteral("emphasis2"), colorOf(drift::textRoleStyle(s, 3))},
        {QStringLiteral("emphasis3"), colorOf(drift::textRoleStyle(s, 4))},
        {QStringLiteral("chunking"), drift::captionChunkingToString(s.caption.chunking)},
        {QStringLiteral("wordsPerLine"), s.caption.wordsPerLine},
        {QStringLiteral("linesPerPage"), s.caption.linesPerPage},
        {QStringLiteral("maxChars"), s.caption.maxChars},
        {QStringLiteral("hidePunctuation"), s.caption.hidePunctuation},
        {QStringLiteral("caseOverride"), drift::textCaseToString(s.caption.caseOverride)},
        {QStringLiteral("fontFamily"), s.fontFamily},
        {QStringLiteral("fontWeight"), s.fontWeight},
        {QStringLiteral("pixelSize"), s.pixelSize},
        {QStringLiteral("animationIn"), s.animation.in.presetId},
        {QStringLiteral("emoji"), drift::captionEmojiToString(s.caption.emoji)},
        {QStringLiteral("autoEmphasis"), s.caption.autoEmphasis},
        {QStringLiteral("positionY"), s.caption.positionY},
    };
}

void CaptionStyleController::setCustomization(int track, int clip, const QVariantMap &m)
{
    drift::Clip *c = subtitleClip(track, clip);
    if (!c)
        return;
    endPreview();
    m_app->beginImplicitPreviewDrag(tr("Customize captions"));
    drift::TextStyle &s = c->textStyle;
    const auto has = [&m](const char *key) { return m.contains(QLatin1String(key)); };
    const auto str = [&m](const char *key) { return m.value(QLatin1String(key)).toString(); };
    const auto integer = [&m](const char *key) { return m.value(QLatin1String(key)).toInt(); };

    if (has("textColor"))
        s.setPrimaryColor(QColor(str("textColor")));
    if (has("activeColor") || has("activeBgEnabled") || has("activeBg")) {
        if (s.accent.rule == drift::WordAccentRule::None)
            s.accent.rule = drift::WordAccentRule::Karaoke;
        drift::WordRoleStyle &r = roleAt(s, drift::kRoleActive);
        if (has("activeColor"))
            setRoleColor(s, drift::kRoleActive, str("activeColor"));
        if (has("activeBgEnabled"))
            r.highlight.enabled = m.value(QStringLiteral("activeBgEnabled")).toBool();
        if (has("activeBg"))
            r.highlight.color = QColor(str("activeBg"));
        if (drift::wordAccentRuleRole(s.accent.rule) == drift::kRoleActive) {
            s.accent.colorEnabled = r.colorEnabled;
            s.accent.color = r.color;
            s.accent.highlight = r.highlight;
        }
    }
    for (int i = 0; i < 3; ++i) {
        const QByteArray key = "emphasis" + QByteArray::number(i + 1);
        if (has(key.constData()))
            setRoleColor(s, drift::kRoleEmphasis1 + i, str(key.constData()));
    }
    if (has("chunking"))
        s.caption.chunking = drift::captionChunkingFromString(str("chunking"));
    if (has("wordsPerLine"))
        s.caption.wordsPerLine = std::clamp(integer("wordsPerLine"), 0, 32);
    if (has("linesPerPage"))
        s.caption.linesPerPage = std::clamp(integer("linesPerPage"), 1, 8);
    if (has("maxChars"))
        s.caption.maxChars = std::clamp(integer("maxChars"), 1, 200);
    if (has("hidePunctuation"))
        s.caption.hidePunctuation = m.value(QStringLiteral("hidePunctuation")).toBool();
    if (has("caseOverride"))
        s.caption.caseOverride = drift::textCaseFromString(str("caseOverride"));
    if (has("fontFamily"))
        s.fontFamily = str("fontFamily");
    if (has("fontWeight"))
        s.fontWeight = std::clamp(integer("fontWeight"), 100, 900);
    if (has("pixelSize"))
        s.pixelSize = std::clamp(integer("pixelSize"), 8, 800);
    if (has("animationIn")) {
        s.animation.in = drift::TextAnimationSlot{};
        s.animation.in.presetId = str("animationIn");
    }
    if (has("emoji"))
        s.caption.emoji = drift::captionEmojiFromString(str("emoji"));
    if (has("autoEmphasis"))
        s.caption.autoEmphasis = m.value(QStringLiteral("autoEmphasis")).toBool();
    if (has("positionY"))
        s.caption.positionY = std::clamp(m.value(QStringLiteral("positionY")).toDouble(), -1.0, 1.0);
    s.packId.clear();
    m_app->emitPreviewEdit(track, clip, {QStringLiteral("style.*")});
    emit appliedChanged();
}

QString CaptionStyleController::saveCustomization(int track, int clip, const QString &label)
{
    m_app->commitPreviewDrag();
    return m_app->saveTextStyleAsPreset(track, clip, label);
}
