#include "engine/render2d/text/SkiaTextPainter.h"

#include "engine/render2d/generators/ParticleSim.h"
#include "engine/render2d/generators/SkiaGeneratorPainter.h"
#include "engine/render2d/skia/SkiaPath.h"
#include "engine/render2d/skia/SkiaShading.h"
#include "engine/render2d/text/SkiaTextGeometry.h"
#include "engine/render2d/text/SkiaTextEffects.h"
#include "engine/render2d/text/TextPieceMatrices.h"
#include "engine/render2d/vector/SkiaVectorResources.h"
#include "core/text/animation/TextAnimationPreset.h"

#include <QCache>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <vector>

#include "include/core/SkBitmap.h"
#include "include/core/SkBlendMode.h"
#include "include/core/SkBlurTypes.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColorFilter.h"
#include "include/core/SkImage.h"
#include "include/core/SkMatrix.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkPathEffect.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkRRect.h"
#include "include/core/SkSamplingOptions.h"
#include "include/core/SkTextBlob.h"
#include "include/effects/SkGradient.h"
#include "include/effects/SkImageFilters.h"

namespace drift::skia {

namespace {

SkRect toSkRect(const QRectF &r)
{
    return SkRect::MakeXYWH(float(r.x()), float(r.y()), float(r.width()), float(r.height()));
}

// One laid-out piece with its geometry already in Skia form, so paint() only issues draws.
struct Piece
{
    SkPath glyphs;
    QRectF cellRect;
    QRectF inkRect;
    double baselineY = 0.0;
    int line = 0;
    int wordIndex = 0;
    bool accent = false;
    int role = 0;
    QColor markColor;
    SkFont font;             // the outline's font, to draw a substitute glyph in
    sk_sp<SkTextBlob> emoji; // colour-glyph cluster (no outline), drawn as glyphs in block coordinates
};

struct BlockGeometry
{
    QList<Piece> pieces;
};

QMutex g_geometryMutex;
QCache<quint64, std::shared_ptr<const BlockGeometry>> g_geometryCache(48);
QMutex g_sweepMutex;
QCache<quint64, SkPath> g_sweepCache(4096);

// Glyph paths and colour-glyph blobs for a fragment set, built once per layout.
std::shared_ptr<const BlockGeometry> geometryFor(const text::FragmentSet &set)
{
    const quint64 key = set.key;
    {
        QMutexLocker lock(&g_geometryMutex);
        if (const auto *hit = g_geometryCache.object(key))
            return *hit;
    }
    auto geometry = std::make_shared<BlockGeometry>();
    geometry->pieces.reserve(set.frags.size());
    for (const text::StyledWord &word : set.frags) {
        Piece piece;
        piece.cellRect = word.cellRect;
        piece.inkRect = word.inkRect;
        piece.baselineY = word.baselineY;
        piece.line = word.line;
        piece.wordIndex = word.index;
        piece.accent = word.accent;
        piece.role = word.role;
        piece.markColor = word.markColor;
        if (word.geometry) {
            const text::PieceGeometry &pieceGeometry = *word.geometry;
            if (word.colour) {
                piece.emoji = SkTextBlob::MakeFromPosGlyphs(pieceGeometry.glyphs, pieceGeometry.positions,
                                                            pieceGeometry.font);
            } else {
                piece.glyphs = pieceGeometry.path;
                piece.font = pieceGeometry.font;
            }
        }
        geometry->pieces.append(piece);
    }
    QMutexLocker lock(&g_geometryMutex);
    g_geometryCache.insert(key, new std::shared_ptr<const BlockGeometry>(geometry));
    return geometry;
}

Bend bendFor(const QList<text::StyledWord> &words, const TextStyle &style, double renderScale)
{
    Bend bend;
    const double rise = text::textBendRise(style) * renderScale;
    if (rise < 0.5 || words.isEmpty())
        return bend;
    for (const text::StyledWord &word : words) {
        if (word.line != words.first().line)
            return bend; // multi-line blocks stay straight
    }
    double left = words.first().cellRect.left();
    double right = words.first().cellRect.right();
    for (const text::StyledWord &word : words) {
        left = qMin(left, word.cellRect.left());
        right = qMax(right, word.cellRect.right());
    }
    const double width = right - left;
    if (width < 1.0)
        return bend;
    bend.active = true;
    bend.up = style.pathBend > 0.0;
    bend.left = left;
    bend.width = width;
    bend.baseline = words.first().baselineY;
    bend.radius = (width * width / 4.0 + rise * rise) / (2.0 * rise);
    bend.sweep = 2.0 * std::asin(qMin(1.0, width / (2.0 * bend.radius)));
    bend.arcLen = bend.radius * bend.sweep;
    const double mid = left + width / 2.0;
    bend.centre = bend.up ? QPointF(mid, bend.baseline + (bend.radius - rise))
                          : QPointF(mid, bend.baseline - (bend.radius - rise));
    return bend;
}

// Whether any enabled layer changes with time on its own (moving gradients, shader effects).
bool timeDrivenPaint(const TextStyle &style)
{
    for (const TextShadingLayer &layer : style.layers) {
        if (!layer.enabled)
            continue;
        if (layer.sketchBoilFrames > 0)
            return true;
        if (layer.paint.kind == TextPaintKind::Gradient && !qFuzzyIsNull(layer.paint.gradient.offsetSpeed))
            return true;
        if (layer.paint.kind == TextPaintKind::Effect && textEffectIsAnimated(layer.paint.effect))
            return true;
    }
    return false;
}

double widestStroke(const TextStyle &style)
{
    double w = textStrokeWidth(style, false);
    for (int r = 1; r < kWordRoleCount; ++r) {
        const WordRoleStyle rs = textRoleStyle(style, r);
        if (rs.strokeEnabled)
            w = qMax(w, rs.strokeWidth);
    }
    return w;
}

// A soft-edged reveal across `box`: opaque behind the front, clear ahead of it. `angleDeg` is the
// direction the front travels, `progress` how far it has come (0 = nothing shown).
sk_sp<SkShader> wipeShader(const QRectF &box, double angleDeg, double progress, double softness)
{
    const double rad = qDegreesToRadians(angleDeg);
    const QPointF dir(std::cos(rad), std::sin(rad));
    double lo = std::numeric_limits<double>::max(), hi = std::numeric_limits<double>::lowest();
    for (const QPointF &corner : {box.topLeft(), box.topRight(), box.bottomLeft(), box.bottomRight()}) {
        const double t = QPointF::dotProduct(corner, dir);
        lo = qMin(lo, t);
        hi = qMax(hi, t);
    }
    const double len = qMax(1.0, hi - lo);
    const double soft = qBound(0.0, softness, 1.0);
    const double front = qBound(0.0, progress, 1.0) * (1.0 + soft);
    const QPointF origin = dir * lo;
    const SkPoint pts[2] = {SkPoint::Make(float(origin.x()), float(origin.y())),
                            SkPoint::Make(float(origin.x() + dir.x() * len), float(origin.y() + dir.y() * len))};
    const SkColor4f colors[2] = {SkColors::kWhite, SkColors::kTransparent};
    const float pos[2] = {float(qBound(0.0, front - soft, 1.0)), float(qBound(0.0, front, 1.0))};
    const SkGradient::Colors stops{SkSpan<const SkColor4f>(colors, 2), SkSpan<const float>(pos, 2), SkTileMode::kClamp};
    return SkShaders::LinearGradient(pts, SkGradient{stops, SkGradient::Interpolation{}});
}

QColor withAlpha(const QColor &c, double factor)
{
    QColor out = c;
    out.setAlphaF(static_cast<float>(qBound(0.0, c.alphaF() * factor, 1.0)));
    return out;
}

// The state of the effects that run on a word's own clock at this instant, worked out once so the
// painter and its cache key agree. Everything here rests at 1 / absent outside its window.
struct WordFx
{
    QHash<int, double> emojiScale; // word index -> pop scale, only while != 1
    QHash<int, double> sweep;      // word index -> underline growth 0..1, for sweeping role underlines
    int tweenFrom = -1;            // the Active pill glides from this word's cell ...
    double tweenProgress = 1.0;    // ... this far (eased) to the active word's
    quint64 hash = 0;
};

WordFx wordFxFor(const TextPaintRequest &request)
{
    WordFx fx;
    const textanim::WordTiming &timing = request.timing;
    if (request.timelineUs < 0 || timing.isEmpty() || !request.set)
        return fx;
    const TextStyle &style = request.style;
    const TimeUs t = request.timelineUs;
    const int active = style.accent.rule == WordAccentRule::Karaoke ? request.activeWordIndex : -1;
    const auto timed = [&](int word) { return word >= 0 && word < timing.startUs.size() && word < timing.endUs.size(); };
    for (const text::StyledWord &w : request.set->frags) {
        if (!timed(w.index))
            continue;
        if (w.colour && !fx.emojiScale.contains(w.index)) {
            const double scale = text::emojiPopScale(t - timing.startUs.at(w.index));
            if (!qFuzzyCompare(scale, 1.0))
                fx.emojiScale.insert(w.index, scale);
        }
        const int role = w.index == active && w.role == kRoleBase ? kRoleActive : w.role;
        if (role > 0) {
            const WordRoleStyle rs = textRoleStyle(style, role);
            if (rs.underline.enabled && rs.underline.sweep && !fx.sweep.contains(w.index))
                fx.sweep.insert(w.index, text::wordSweepProgress(t, timing.startUs.at(w.index), timing.endUs.at(w.index)));
        }
    }
    if (active > 0 && timed(active)) {
        if (const std::optional<TextHighlight> pill = text::highlightFor(style, kRoleActive)) {
            const double progress = text::pillTweenProgress(*pill, t - timing.startUs.at(active));
            if (pill->tweenMs > 0 && t - timing.startUs.at(active) < qint64(pill->tweenMs) * 1000) {
                fx.tweenFrom = active - 1;
                fx.tweenProgress = progress;
            }
        }
    }
    const auto q = [](double v) { return qint64(std::llround(v * 1000.0)); };
    quint64 h = qHashMulti(0, fx.tweenFrom, q(fx.tweenProgress));
    for (auto it = fx.emojiScale.constBegin(); it != fx.emojiScale.constEnd(); ++it)
        h += qHashMulti(1, it.key(), q(it.value()));
    for (auto it = fx.sweep.constBegin(); it != fx.sweep.constEnd(); ++it)
        h += qHashMulti(2, it.key(), q(it.value()));
    fx.hash = h;
    return fx;
}

// The samples a text block's grains are shed from. `cells` are the sample cells' centres in painter
// space (bleed applied), in emission order, `pitch` px wide: the squares the painter hides as their
// grains leave and shows as they land.
struct TextGrains
{
    particles::TextEmitter emitter;
    std::vector<SkPoint> cells;
    int pitch = 1;
};

QMutex g_grainsMutex;
QCache<quint64, std::shared_ptr<const TextGrains>> g_grainsCache(1024);

// Share of a disintegrate / dust slot over which the grains leave or land; the rest of the slot is
// their flight.
constexpr double kGrainSpan = 0.65;

class AnimatedTextPainter final : public VectorPainter
{
public:
    AnimatedTextPainter(QSize size, quint64 key, const TextPaintRequest &request,
                        std::shared_ptr<const BlockGeometry> geometry, const Bend &bend, double bleedPx, WordFx fx,
                        std::shared_ptr<const TextGrains> grains = nullptr)
        : m_size(size), m_key(key == 0 ? 0 : (key | 1)), m_style(request.style), m_scale(request.renderScale),
          m_worldScale(request.worldScale > 0.0 ? request.worldScale : request.renderScale),
          m_set(request.set), m_geometry(std::move(geometry)), m_frame(request.frame), m_bend(bend),
          m_bleed(bleedPx), m_timeSec(request.timeSec), m_frameRate(request.frameRate),
          m_grouping(request.anchorGrouping),
          m_alignment(request.anchorAlignment), m_activeWord(request.activeWordIndex), m_fx(std::move(fx)),
          m_pass(request.fillPass), m_layerFrom(request.layerFrom), m_layerTo(request.layerTo),
          m_frameRect(request.frameBackgroundOffset, request.layoutRect.size()), m_grains(std::move(grains))
    {
        m_style.keyframes.clear();
        for (int r = 0; r < kWordRoleCount; ++r)
            m_roles.append(textRoleStyle(m_style, r));
        m_outer = SkMatrix::RotateDeg(float(m_frame.block.rotation + request.clipRotationDeg));
        m_outer.preConcat(SkMatrix::Scale(float(m_frame.block.scale), float(m_frame.block.scale)));
        prepare();
    }

    QSize size() const override { return m_size; }
    quint64 cacheKey() const override { return m_key; }

    void paint(SkCanvas &canvas) const override
    {
        canvas.translate(float(m_bleed), float(m_bleed));
        const textanim::BlockProps &block = m_frame.block;
        const int hidden = m_grains ? m_grains->emitter.emittedCount(block.particleClockSec) : 0;
        if (m_grains && hidden > 0 && hidden == int(m_grains->cells.size())) {
            paintGrains(canvas, 0);
            return;
        }
        if (block.sliceProgress >= 0.0 && !m_set->ink.isEmpty()) {
            const int count = block.sliceCount;
            const QPointF c = m_set->ink.center();
            const double rad = qDegreesToRadians(block.sliceAngle);
            const double extent = std::abs(m_set->ink.width() * std::sin(rad)) + std::abs(m_set->ink.height() * std::cos(rad));
            constexpr double kStagger = 0.6;
            constexpr float kFar = 1e5f;
            for (int k = 0; k < count; ++k) {
                const double t = count > 1 ? double(k) / (count - 1) : 0.0;
                const double pk = qBound(0.0, block.sliceProgress * (1.0 + kStagger) - kStagger * t, 1.0);
                if (pk <= 0.0)
                    continue;
                const float top = k == 0 ? -kFar : float(-extent / 2.0 + extent * k / count);
                const float bottom = k == count - 1 ? kFar : float(-extent / 2.0 + extent * (k + 1) / count);
                canvas.save();
                canvas.translate(float(c.x()), float(c.y()));
                canvas.rotate(float(block.sliceAngle));
                canvas.clipRect(SkRect::MakeLTRB(-kFar, top, kFar, bottom));
                canvas.translate(float((k % 2 ? 1.0 : -1.0) * block.sliceOffsetPx * (1.0 - pk)), 0.0f);
                canvas.rotate(float(-block.sliceAngle));
                canvas.translate(float(-c.x()), float(-c.y()));
                SkPaint alpha;
                alpha.setAlphaf(float(pk));
                canvas.saveLayer(nullptr, &alpha);
                paintContent(canvas);
                canvas.restore();
                canvas.restore();
            }
        } else {
            paintContent(canvas);
        }

        if (m_frame.block.wipeProgress >= 0.0) {
            SkPaint mask;
            mask.setBlendMode(SkBlendMode::kDstIn);
            mask.setShader(wipeShader(m_set->ink, m_frame.block.wipeAngle, m_frame.block.wipeProgress,
                                      m_frame.block.wipeSoftness));
            canvas.drawPaint(mask);
        }
        if (m_grains)
            paintGrains(canvas, hidden);
    }

private:
    // The cells whose grains have left (or not yet landed) are cut out of the text, then the grains
    // fly over it. Both read the same emission clock, so a pixel goes the moment its grain appears.
    void paintGrains(SkCanvas &canvas, int hidden) const
    {
        const textanim::BlockProps &block = m_frame.block;
        if (hidden > 0) {
            SkPaint cut;
            cut.setBlendMode(SkBlendMode::kDstOut);
            cut.setStrokeWidth(float(m_grains->pitch));
            cut.setStrokeCap(SkPaint::kSquare_Cap);
            canvas.drawPoints(SkCanvas::kPoints_PointMode, SkSpan<const SkPoint>(m_grains->cells.data(), size_t(hidden)), cut);
        }
        if (!paintsDecorations())
            return;
        const particles::Frame grains = particles::simulateText(m_grains->emitter, block.particles, block.particleClockSec);
        paintParticles(canvas, m_scale, particles::textParams(block.particles), grains, QString());
    }

    // The box, pills, echo, underlines, caret and particles belong to the bottom range of a split stack.
    bool paintsDecorations() const
    {
        return m_pass == TextFillPass::Full || (m_pass == TextFillPass::SkipVideoFill && m_layerFrom == 0);
    }

    bool drawsLayer(int index) const
    {
        if (m_pass == TextFillPass::Full)
            return true;
        if (index < m_layerFrom || index >= m_layerTo)
            return false;
        return (m_pass == TextFillPass::VideoFillMatte) == (videoFillOf(m_style.layers.at(index)) != nullptr);
    }

    void paintGlyphIndex(SkCanvas &canvas) const
    {
        int words = 1, lines = 1;
        for (const Piece &piece : m_pieces) {
            words = qMax(words, piece.wordIndex + 1);
            lines = qMax(lines, piece.line + 1);
        }
        const auto code = [](int ordinal, int count) {
            return uint8_t(qBound(1, qRound(double(ordinal + 1) / count * 255.0), 255));
        };
        for (int i = 0; i < m_pieces.size(); ++i) {
            if (!visible(i))
                continue;
            const Piece &piece = m_pieces.at(i);
            SkPaint paint;
            paint.setAntiAlias(true);
            paint.setColor(SkColorSetARGB(uint8_t(qBound(0, qRound(props(i).opacity * 255.0), 255)),
                                          code(i, static_cast<int>(m_pieces.size())), code(piece.wordIndex, words),
                                          code(piece.line, lines)));
            canvas.save();
            canvas.concat(m_matrices.at(i));
            if (piece.emoji)
                canvas.drawRect(toSkRect(piece.inkRect), paint);
            else
                canvas.drawPath(piece.glyphs, paint);
            canvas.restore();
        }
    }

    void paintContent(SkCanvas &canvas) const
    {
        if (m_pass == TextFillPass::GlyphIndex) {
            paintGlyphIndex(canvas);
            return;
        }
        SkPaint fill;
        fill.setAntiAlias(true);
        const bool decorations = paintsDecorations();

        if (decorations && m_style.boxEnabled && !m_set->ink.isEmpty()) {
            const QMarginsF padding = m_style.boxPaddingInsets() * m_scale;
            const QRectF box = (m_style.boxFrame ? m_frameRect : m_set->ink).marginsAdded(padding);
            fill.setColor(toSkColor(m_style.boxColor));
            const float r = float(m_style.boxRadius * m_scale);
            canvas.drawRoundRect(toSkRect(box), r, r, fill);
            const TextShadingLayer &border = m_style.boxBorder;
            const double width = qMax(0.0, border.width) * m_scale;
            if (border.enabled && border.opacity > 0.0 && width > 0.0) {
                const ShadingLayerGroup group = beginShadingLayer(canvas, border, m_scale);
                canvas.save();
                canvas.translate(float(border.offsetX * m_scale), float(border.offsetY * m_scale));
                SkPaint stroke;
                stroke.setAntiAlias(true);
                stroke.setStyle(SkPaint::kStroke_Style);
                applyStrokeJoin(stroke, border.join, border.miterLimit);
                stroke.setStrokeCap(SkPaint::kRound_Cap);
                stroke.setStrokeWidth(float(border.strokeAlign == StrokeAlign::Center ? width : width * 2.0));
                stroke.setPathEffect(strokePathEffectFor(border, width, m_scale, m_timeSec, m_frameRate));
                applyShadingPaint(stroke, border.paint, box, m_timeSec, 1.0, -1.0, m_frameRate);
                const SkRRect outline = SkRRect::MakeRectXY(toSkRect(box), r, r);
                if (border.strokeAlign == StrokeAlign::Inside)
                    canvas.clipRRect(outline, SkClipOp::kIntersect, true);
                else if (border.strokeAlign == StrokeAlign::Outside)
                    canvas.clipRRect(outline, SkClipOp::kDifference, true);
                // A square frame has actual corners for the selected stroke join.
                if (outline.isRect())
                    canvas.drawRect(outline.rect(), stroke);
                else
                    canvas.drawRRect(outline, stroke);
                canvas.restore();
                endShadingLayer(canvas, group);
            }
        }

        // Pills follow the straight cell geometry, which a bent line no longer has.
        if (decorations && !m_bend.active) {
            bool tweened = false;
            for (int i = 0; i < m_pieces.size(); ++i) {
                if (!visible(i))
                    continue;
                const Piece &piece = m_pieces.at(i);
                const std::optional<TextHighlight> highlight = text::highlightFor(m_style, piece.role);
                if (!highlight)
                    continue;
                const double pad = highlight->padding * m_scale;
                const float r = float(highlight->radius * m_scale);
                fill.setColor(toSkColor(withAlpha(highlight->color, props(i).opacity)));
                QRectF rect = piece.cellRect;
                if (m_fx.tweenFrom >= 0 && piece.role == kRoleActive && piece.wordIndex == m_activeWord) {
                    if (tweened)
                        continue;
                    tweened = true;
                    rect = text::lerpPillRect(wordCell(m_fx.tweenFrom), wordCell(piece.wordIndex), m_fx.tweenProgress);
                }
                canvas.save();
                canvas.concat(m_matrices.at(i));
                canvas.drawRoundRect(toSkRect(rect.adjusted(-pad, -pad, pad, pad)), r, r, fill);
                canvas.restore();
            }
        }

        if (decorations)
            drawEcho(canvas);

        // Fully opaque fragments are drawn layer by layer, so every stroke sits under every fill.
        // A fragment mid-fade is drawn on its own translucent layer instead, so the stroke and
        // fill fade as one and the stroke never shows through the glyph.
        QList<int> solid, fading;
        for (int i = 0; i < m_pieces.size(); ++i) {
            if (!visible(i))
                continue;
            (props(i).opacity >= 0.999 ? solid : fading).append(i);
        }
        for (int l = 0; l < m_style.layers.size(); ++l)
            if (drawsLayer(l))
                drawLayer(canvas, m_style.layers.at(l), solid, 1.0);
        for (int i : fading) {
            SkPaint alpha;
            alpha.setAlphaf(float(props(i).opacity));
            canvas.saveLayer(nullptr, &alpha);
            for (int l = 0; l < m_style.layers.size(); ++l)
                if (drawsLayer(l))
                    drawLayer(canvas, m_style.layers.at(l), {i}, 1.0);
            canvas.restore();
        }

        if (!decorations)
            return;
        drawUnderline(canvas);
        drawRoleUnderlines(canvas);
        drawStrikethrough(canvas);
        drawCaret(canvas);
    }

    const textanim::FragmentProps &props(int i) const
    {
        static const textanim::FragmentProps kIdentity;
        return i < m_frame.props.size() ? m_frame.props.at(i) : kIdentity;
    }

    bool visible(int i) const
    {
        const textanim::FragmentProps &p = props(i);
        if (!p.hidden && p.opacity > 0.001 && !m_fx.emojiScale.isEmpty()) {
            const auto it = m_fx.emojiScale.constFind(m_pieces.at(i).wordIndex);
            if (it != m_fx.emojiScale.constEnd() && *it <= 0.001 && m_pieces.at(i).emoji)
                return false;
        }
        return !p.hidden && p.opacity > 0.001;
    }

    // The union of a word's cells, the rect the Active pill glides between.
    QRectF wordCell(int word) const
    {
        QRectF box;
        for (const Piece &piece : m_pieces)
            if (piece.wordIndex == word)
                box = box.isNull() ? piece.cellRect : box.united(piece.cellRect);
        return box;
    }

    void prepare()
    {
        m_pieces = m_geometry->pieces;
        // The word being spoken takes the Active role on top of the cached layout: no reflow, so its
        // scale is a transform about the word's centre.
        const bool followsSpeech = m_style.accent.rule == WordAccentRule::Karaoke && m_activeWord >= 0;
        for (Piece &piece : m_pieces) {
            if (followsSpeech && piece.wordIndex == m_activeWord && piece.role == kRoleBase) {
                piece.role = kRoleActive;
                piece.accent = true;
            }
        }
        for (int i = 0; i < m_pieces.size(); ++i) {
            if (const char32_t cp = props(i).scrambleCp; cp != 0 && !m_pieces.at(i).emoji)
                substituteGlyph(m_pieces[i], cp);
        }
        PieceMotion motion;
        motion.props = &m_frame.props;
        motion.grouping = m_grouping;
        motion.alignment = m_alignment;
        motion.ink = m_set->ink;
        motion.bend = &m_bend;
        motion.activeWord = followsSpeech ? m_activeWord : -1;
        motion.activeScale = m_roles.at(kRoleActive).scale;
        motion.emojiScale = &m_fx.emojiScale;
        m_matrices.resize(m_pieces.size());
        computePieceMatrices(
            int(m_pieces.size()),
            [this](int i) {
                const Piece &piece = m_pieces.at(i);
                return PieceBox{piece.cellRect, piece.baselineY, piece.line, piece.wordIndex, piece.role, bool(piece.emoji)};
            },
            motion, m_matrices.data());
        m_strokeWidthPx = widestStroke(m_style) * m_scale;
        if (const TextShadingLayer *stroke = firstTextLayerOfKind(m_style.layers, TextLayerKind::Stroke, true))
        {
            m_strokeJoin = stroke->join;
            m_strokeMiter = stroke->miterLimit;
        }
    }

    // The glyph alone, shaped from the piece's own font and centred in its cell on the baseline.
    static void substituteGlyph(Piece &piece, char32_t cp)
    {
        const SkGlyphID glyph = piece.font.unicharToGlyph(SkUnichar(cp));
        if (glyph == 0)
            return;
        const std::optional<SkPath> outline = piece.font.getPath(glyph);
        if (!outline)
            return;
        const float x = float(piece.cellRect.center().x()) - piece.font.getWidth(glyph) * 0.5f;
        piece.glyphs = outline->makeTransform(SkMatrix::Translate(x, float(piece.baselineY)));
    }

    // The front-most enabled fill: the one the legacy accent colour overrides.
    bool isPrimaryFill(const TextShadingLayer &layer) const
    {
        return &layer == firstTextLayerOfKind(m_style.layers, TextLayerKind::Fill, true);
    }

    bool inScope(const TextShadingLayer &layer, const Piece &piece) const
    {
        switch (layer.scope) {
        case TextLayerScope::All:
            return true;
        case TextLayerScope::Base:
            return !piece.accent;
        case TextLayerScope::Accent:
            return piece.accent;
        case TextLayerScope::Role:
            return piece.role == layer.scopeRole;
        }
        return true;
    }

    // Where a gradient maps for this piece.
    QRectF paintBoxFor(TextGradientSpace space, int i) const
    {
        const Piece &piece = m_pieces.at(i);
        switch (space) {
        case TextGradientSpace::Block:
            return m_set->ink;
        case TextGradientSpace::Glyph:
            return piece.inkRect;
        case TextGradientSpace::Line: {
            QRectF box;
            for (const Piece &other : m_pieces)
                if (other.line == piece.line)
                    box = box.isNull() ? other.inkRect : box.united(other.inkRect);
            return box;
        }
        case TextGradientSpace::Word: {
            QRectF box;
            for (const Piece &other : m_pieces)
                if (other.wordIndex == piece.wordIndex)
                    box = box.isNull() ? other.inkRect : box.united(other.inkRect);
            return box;
        }
        case TextGradientSpace::AccentRun: {
            // The contiguous run of accented words this piece belongs to; a plain piece maps to
            // the whole block.
            if (!piece.accent)
                return m_set->ink;
            int lo = i, hi = i;
            while (lo > 0 && m_pieces.at(lo - 1).accent && m_pieces.at(lo - 1).line == piece.line)
                --lo;
            while (hi + 1 < m_pieces.size() && m_pieces.at(hi + 1).accent && m_pieces.at(hi + 1).line == piece.line)
                ++hi;
            QRectF box;
            for (int k = lo; k <= hi; ++k)
                box = box.isNull() ? m_pieces.at(k).inkRect : box.united(m_pieces.at(k).inkRect);
            return box;
        }
        }
        return m_set->ink;
    }

    // The paint for one piece of one layer: the layer's own paint, or the animator's / accent's
    // colour override.
    void layerPaint(SkPaint &paint, const TextShadingLayer &layer, int i, double alpha) const
    {
        const Piece &piece = m_pieces.at(i);
        const textanim::FragmentProps &p = props(i);
        paint.setShader(nullptr);
        paint.setColorFilter(nullptr);
        if (m_pass == TextFillPass::VideoFillMatte) {
            paint.setColor(toSkColor(withAlpha(Qt::white, alpha)));
            return;
        }
        std::optional<QColor> override;
        if (layer.kind == TextLayerKind::Fill) {
            if (p.fillColor)
                override = *p.fillColor;
            else if (isPrimaryFill(layer) && piece.markColor.isValid())
                override = piece.markColor;
            else if (piece.accent && m_roles.at(piece.role).colorEnabled && isPrimaryFill(layer))
                override = m_roles.at(piece.role).color;
            alpha *= p.fillOpacity;
        } else if (layer.kind == TextLayerKind::Stroke) {
            if (p.strokeColor)
                override = *p.strokeColor;
            else if (piece.accent && m_roles.at(piece.role).strokeEnabled)
                override = m_roles.at(piece.role).strokeColor;
            alpha *= p.strokeOpacity;
        }
        if (override) {
            paint.setColor(toSkColor(withAlpha(*override, alpha)));
            return;
        }
        const TextPaint &tp = layer.paint;
        const QRectF box = paintBoxFor(tp.kind == TextPaintKind::Gradient ? tp.gradient.space : TextGradientSpace::Block, i);
        applyShadingPaint(paint, tp, box, m_timeSec, alpha, m_frame.block.wipeProgress, m_frameRate);
    }

    // A clip shader, not a mask filter: Ganesh drops SkShaderMaskFilter on some glyph paths. It holds
    // until drawPiece restores the canvas.
    void applyFragmentWipe(SkCanvas &canvas, int i) const
    {
        const textanim::FragmentProps &p = props(i);
        if (p.wipeProgress < 0.0)
            return;
        canvas.clipShader(wipeShader(m_pieces.at(i).cellRect, p.wipeAngle, p.wipeProgress, p.wipeSoftness));
    }

    // One layer of the stack over the given pieces. Pieces are bucketed by their own blur so
    // a handful of transitional fragments do not force a filter over the whole block.
    void drawLayer(SkCanvas &canvas, const TextShadingLayer &layer, const QList<int> &pieces, double alpha) const
    {
        if (!layer.enabled || layer.opacity <= 0.0 || pieces.isEmpty())
            return;
        QList<int> scoped;
        for (int i : pieces)
            if (inScope(layer, m_pieces.at(i)))
                scoped.append(i);
        if (scoped.isEmpty())
            return;

        const ShadingLayerGroup group = beginShadingLayer(canvas, layer, m_scale);
        canvas.translate(float(layer.offsetX * m_scale), float(layer.offsetY * m_scale));

        // Bucket by the animator's per-fragment blur (quantised to half a pixel).
        QMap<int, QList<int>> buckets;
        for (int i : scoped)
            buckets[qRound(props(i).blurPx * 2.0)].append(i);
        for (auto it = buckets.constBegin(); it != buckets.constEnd(); ++it) {
            const double sigma = it.key() / 2.0;
            if (sigma > 0.0) {
                SkPaint bp;
                bp.setImageFilter(SkImageFilters::Blur(float(sigma), float(sigma), nullptr));
                canvas.saveLayer(nullptr, &bp);
            }
            for (int i : it.value())
                drawPiece(canvas, layer, i, alpha);
            if (sigma > 0.0)
                canvas.restore();
        }

        canvas.translate(float(-layer.offsetX * m_scale), float(-layer.offsetY * m_scale));
        endShadingLayer(canvas, group);
    }

    void drawPiece(SkCanvas &canvas, const TextShadingLayer &layer, int i, double alpha) const
    {
        const Piece &piece = m_pieces.at(i);
        const textanim::FragmentProps &p = props(i);
        canvas.save();
        canvas.concat(m_matrices.at(i));
        SkPaint paint;
        paint.setAntiAlias(true);
        switch (layer.kind) {
        case TextLayerKind::Fill:
            layerPaint(paint, layer, i, alpha);
            applyFragmentWipe(canvas, i);
            if (piece.emoji) {
                drawEmoji(canvas, piece, nullptr);
            } else {
                paint.setPathEffect(fillPathEffectFor(layer, m_scale, m_timeSec, m_frameRate));
                canvas.drawPath(piece.glyphs, paint);
            }
            break;
        case TextLayerKind::Stroke: {
            double width = (piece.accent && m_roles.at(piece.role).strokeEnabled ? m_roles.at(piece.role).strokeWidth : layer.width)
                           + p.strokeWidthDelta / m_scale;
            width = qMax(0.0, width) * m_scale;
            if (width <= 0.0)
                break;
            layerPaint(paint, layer, i, alpha);
            applyFragmentWipe(canvas, i);
            if (piece.emoji) {
                // The bitmap's alpha, dilated by the stroke width and tinted: the same ring an
                // outlined glyph gets.
                SkPaint ring;
                ring.setAlphaf(paint.getAlphaf());
                ring.setImageFilter(SkImageFilters::ColorFilter(
                    SkColorFilters::Blend(paint.getColor() | 0xFF000000, SkBlendMode::kSrcIn),
                    SkImageFilters::Dilate(float(width), float(width), nullptr)));
                drawEmoji(canvas, piece, &ring);
                break;
            }
            paint.setStyle(SkPaint::kStroke_Style);
            // A centred stroke of twice the width grows entirely outward when the fill is drawn
            // over it, which is what the legacy outline did; Inside clips the same stroke to the
            // glyph instead.
            paint.setStrokeWidth(float(layer.strokeAlign != StrokeAlign::Center ? width * 2.0 : width));
            applyStrokeJoin(paint, layer.join, layer.miterLimit);
            applyStrokeCap(paint, layer.cap);
            paint.setPathEffect(strokePathEffectFor(layer, width, m_scale, m_timeSec, m_frameRate));
            if (layer.strokeAlign == StrokeAlign::Inside) {
                canvas.save();
                canvas.clipPath(piece.glyphs, SkClipOp::kIntersect, true);
                canvas.drawPath(piece.glyphs, paint);
                canvas.restore();
            } else {
                canvas.drawPath(piece.glyphs, paint);
            }
            break;
        }
        case TextLayerKind::Shadow:
        case TextLayerKind::Glow: {
            // Shadows and glows are silhouettes: the glyph grown by the stroke, in the layer's colour.
            const double glowAlpha = layer.kind == TextLayerKind::Glow ? qMin(1.0, alpha * p.glow) : alpha;
            paint.setColor(toSkColor(withAlpha(layer.paint.color, glowAlpha)));
            applyFragmentWipe(canvas, i);
            if (piece.emoji) {
                SkPaint silhouette;
                sk_sp<SkImageFilter> dilate =
                    m_strokeWidthPx > 0.0 ? SkImageFilters::Dilate(float(m_strokeWidthPx), float(m_strokeWidthPx), nullptr)
                                          : nullptr;
                silhouette.setImageFilter(SkImageFilters::ColorFilter(
                    SkColorFilters::Blend(toSkColor(layer.paint.color), SkBlendMode::kSrcIn), std::move(dilate)));
                silhouette.setAlphaf(float(glowAlpha));
                drawEmoji(canvas, piece, &silhouette);
                break;
            }
            canvas.drawPath(piece.glyphs, paint);
            if (m_strokeWidthPx > 0.0) {
                paint.setStyle(SkPaint::kStroke_Style);
                paint.setStrokeWidth(float(m_strokeWidthPx * 2.0));
                applyStrokeJoin(paint, m_strokeJoin, m_strokeMiter);
                canvas.drawPath(piece.glyphs, paint);
            }
            break;
        }
        case TextLayerKind::Extrude: {
            if (piece.emoji)
                break;
            if (layer.extrudeLong) {
                const double length = layer.width * m_worldScale;
                if (length < 0.5)
                    break;
                SkVector sweep;
                if (!localSweep(i, layer.extrudeAngle, length, &sweep))
                    break;
                applyLongShadowPaint(paint, layer, piece.glyphs.getBounds(), sweep, alpha);
                applyFragmentWipe(canvas, i);
                canvas.drawPath(sweptGlyphs(i, sweep), paint);
                break;
            }
            const int steps = qMax(1, layer.extrudeSteps);
            const double rad = qDegreesToRadians(layer.extrudeAngle);
            const double depth = layer.width * m_scale;
            // The copies overlap, so the wipe cuts them as one: copy by copy its soft edge would add up.
            const bool wiped = p.wipeProgress >= 0.0;
            if (wiped) {
                applyFragmentWipe(canvas, i);
                canvas.saveLayer(nullptr, nullptr);
            }
            for (int k = steps; k >= 1; --k) {
                const double f = double(k) / steps;
                QColor c = layer.paint.color.darker(100 + int(layer.extrudeDarken * 100.0 * f));
                paint.setColor(toSkColor(withAlpha(c, alpha)));
                canvas.save();
                canvas.translate(float(std::cos(rad) * depth * f), float(std::sin(rad) * depth * f));
                canvas.drawPath(piece.glyphs, paint);
                canvas.restore();
            }
            if (wiped)
                canvas.restore();
            break;
        }
        }
        canvas.restore();
    }

    // The long shadow is a fixed light: its canvas direction and length hold whatever the piece,
    // the block and the clip do, so the sweep is the world vector taken back through their linear parts.
    bool localSweep(int i, double angleDeg, double length, SkVector *out) const
    {
        SkMatrix total = SkMatrix::Concat(m_outer, m_matrices.at(i));
        total.setTranslateX(0.0f);
        total.setTranslateY(0.0f);
        SkMatrix inverse;
        if (!total.invert(&inverse))
            return false;
        const double rad = qDegreesToRadians(angleDeg);
        *out = SkVector::Make(float(std::cos(rad) * length), float(std::sin(rad) * length));
        inverse.mapVectors(SkSpan<SkVector>(out, 1));
        return true;
    }

    // The swept solid of piece `i`, kept per layout so only the first frame pays for the path union.
    SkPath sweptGlyphs(int i, SkVector sweep) const
    {
        const SkPath &glyphs = m_pieces.at(i).glyphs;
        if (props(i).scrambleCp != 0)
            return sweptPath(glyphs, sweep);
        const quint64 key = qHashMulti(m_set->key, i, qRound64(sweep.fX * 100.0), qRound64(sweep.fY * 100.0));
        {
            QMutexLocker lock(&g_sweepMutex);
            if (const SkPath *hit = g_sweepCache.object(key))
                return *hit;
        }
        SkPath swept = sweptPath(glyphs, sweep);
        QMutexLocker lock(&g_sweepMutex);
        g_sweepCache.insert(key, new SkPath(swept), qMax(1, swept.countPoints() / 64));
        return swept;
    }

    void drawEmoji(SkCanvas &canvas, const Piece &piece, const SkPaint *paint) const
    {
        canvas.drawTextBlob(piece.emoji, 0, 0, paint ? *paint : SkPaint());
    }

    // Stroked copies of the block that grow and fade outward; time alone drives the drift.
    void drawEcho(SkCanvas &canvas) const
    {
        const textanim::BlockProps &block = m_frame.block;
        if (block.echoAmount <= 0.0 || m_set->ink.isEmpty())
            return;
        const TextAnimEcho &echo = block.echo;
        const int count = qMax(1, echo.count);
        const double phase = echo.speedHz > 0.0 ? std::fmod(m_timeSec * echo.speedHz, 1.0) : 0.0;
        const QPointF c = m_set->ink.center();
        SkPaint stroke;
        stroke.setAntiAlias(true);
        stroke.setStyle(SkPaint::kStroke_Style);
        stroke.setStrokeWidth(float(qMax(0.5, echo.width * m_scale)));
        stroke.setStrokeJoin(SkPaint::kRound_Join);
        for (int k = count - 1; k >= 0; --k) {
            const double f = k + phase;
            const double alpha = block.echoAmount * qBound(0.0, f * 2.0, 1.0) * (1.0 - f / count);
            if (alpha <= 0.0)
                continue;
            QColor color = echo.color;
            if (echo.rainbow)
                color = QColor::fromHsvF(static_cast<float>(std::fmod(f / count * 0.85, 1.0)), 0.85f, 1.0f);
            stroke.setColor(toSkColor(withAlpha(color, alpha)));
            canvas.save();
            canvas.translate(float(echo.offsetX * f * m_scale), float(echo.offsetY * f * m_scale));
            canvas.translate(float(c.x()), float(c.y()));
            const float grow = float(1.0 + echo.scaleStep / 100.0 * f);
            canvas.scale(grow, grow);
            canvas.translate(float(-c.x()), float(-c.y()));
            for (int i = 0; i < m_pieces.size(); ++i) {
                if (!visible(i) || m_pieces.at(i).emoji)
                    continue;
                canvas.save();
                canvas.concat(m_matrices.at(i));
                canvas.drawPath(m_pieces.at(i).glyphs, stroke);
                canvas.restore();
            }
            canvas.restore();
        }
    }

    void drawUnderline(SkCanvas &canvas) const
    {
        if (m_bend.active || !m_style.underlineEnabled || m_style.underlineWidth <= 0.0)
            return;
        QHash<int, QRectF> perLine;
        for (int i = 0; i < m_pieces.size(); ++i) {
            if (!visible(i))
                continue;
            const Piece &piece = m_pieces.at(i);
            const textanim::FragmentProps &p = props(i);
            const QRectF rule(piece.cellRect.left() + p.dx, piece.baselineY + p.dy + m_style.underlineOffset * m_scale,
                              piece.cellRect.width(), m_style.underlineWidth * m_scale);
            const auto it = perLine.find(piece.line);
            if (it == perLine.end())
                perLine.insert(piece.line, rule);
            else
                *it = it->united(rule);
        }
        SkPaint fill;
        fill.setAntiAlias(true);
        fill.setColor(toSkColor(m_style.underlineColor));
        const float r = float(m_style.underlineWidth * m_scale * 0.5);
        for (const QRectF &rule : std::as_const(perLine))
            canvas.drawRoundRect(toSkRect(rule), r, r, fill);
    }

    // A role's own rule under each of its words; with sweep it grows across the word as it is spoken.
    void drawRoleUnderlines(SkCanvas &canvas) const
    {
        if (m_bend.active)
            return;
        SkPaint fill;
        fill.setAntiAlias(true);
        for (int i = 0; i < m_pieces.size(); ++i) {
            const Piece &piece = m_pieces.at(i);
            if (piece.role <= 0 || !visible(i))
                continue;
            const TextWordUnderline &u = m_roles.at(piece.role).underline;
            if (!u.enabled || u.width <= 0.0)
                continue;
            double right = piece.cellRect.right();
            if (u.sweep) {
                const auto it = m_fx.sweep.constFind(piece.wordIndex);
                if (it == m_fx.sweep.constEnd())
                    continue;
                const QRectF word = wordCell(piece.wordIndex);
                right = qMin(right, word.left() + word.width() * *it);
            }
            if (right <= piece.cellRect.left())
                continue;
            const double thickness = u.width * m_scale;
            const QRectF rule(piece.cellRect.left(), piece.baselineY + u.offset * m_scale, right - piece.cellRect.left(),
                              thickness);
            fill.setColor(toSkColor(withAlpha(u.color, props(i).opacity)));
            canvas.save();
            canvas.concat(m_matrices.at(i));
            canvas.drawRoundRect(toSkRect(rule), float(thickness * 0.5), float(thickness * 0.5), fill);
            canvas.restore();
        }
    }

    // Through the middle of the x-height, in the fill colour; a bent block has no straight line to
    // rule, so it is skipped the same way the underline is.
    void drawStrikethrough(SkCanvas &canvas) const
    {
        if (m_bend.active || !m_style.strikethroughEnabled)
            return;
        const double thickness = qMax(1.0, m_style.pixelSize * 0.06 * m_scale);
        QHash<int, QRectF> perLine;
        for (int i = 0; i < m_pieces.size(); ++i) {
            if (!visible(i))
                continue;
            const Piece &piece = m_pieces.at(i);
            const textanim::FragmentProps &p = props(i);
            const double y = piece.baselineY + p.dy - m_style.pixelSize * 0.28 * m_scale;
            const QRectF rule(piece.cellRect.left() + p.dx, y - thickness * 0.5, piece.cellRect.width(), thickness);
            const auto it = perLine.find(piece.line);
            if (it == perLine.end())
                perLine.insert(piece.line, rule);
            else
                *it = it->united(rule);
        }
        SkPaint fill;
        fill.setAntiAlias(true);
        fill.setColor(toSkColor(textFillColor(m_style, false)));
        for (const QRectF &rule : std::as_const(perLine))
            canvas.drawRect(toSkRect(rule), fill);
    }

    void drawCaret(SkCanvas &canvas) const
    {
        const textanim::CaretState &caret = m_frame.caret;
        if (!caret.visible || m_pieces.isEmpty())
            return;
        double x, baseline;
        if (caret.afterFragment >= 0 && caret.afterFragment < m_pieces.size()) {
            const Piece &piece = m_pieces.at(caret.afterFragment);
            x = piece.cellRect.right() + props(caret.afterFragment).dx;
            baseline = piece.baselineY + props(caret.afterFragment).dy;
        } else {
            const Piece &piece = m_pieces.first();
            x = piece.cellRect.left() + props(0).dx;
            baseline = piece.baselineY + props(0).dy;
        }
        QRectF rect;
        switch (m_style.animation.caret.shape) {
        case TextCaret::Shape::Bar:
            rect = QRectF(x, baseline - caret.heightPx * 0.8, qMax(1.0, caret.widthPx), caret.heightPx);
            break;
        case TextCaret::Shape::Underscore:
            rect = QRectF(x, baseline - caret.heightPx * 0.08, caret.heightPx * 0.6, qMax(1.0, caret.heightPx * 0.08));
            break;
        case TextCaret::Shape::Block:
            rect = QRectF(x, baseline - caret.heightPx * 0.8, caret.heightPx * 0.6, caret.heightPx);
            break;
        }
        SkPaint fill;
        fill.setAntiAlias(true);
        fill.setColor(toSkColor(withAlpha(caret.color, m_style.animation.caret.shape == TextCaret::Shape::Block ? 0.5 : 1.0)));
        canvas.drawRect(toSkRect(rect), fill);
    }

    QSize m_size;
    quint64 m_key;
    TextStyle m_style;
    double m_scale;
    double m_worldScale;
    SkMatrix m_outer; // the linear motion the host applies to the raster: block scale and rotation, clip rotation
    std::shared_ptr<const text::FragmentSet> m_set;
    std::shared_ptr<const BlockGeometry> m_geometry;
    textanim::Frame m_frame;
    Bend m_bend;
    double m_bleed;
    double m_timeSec;
    double m_frameRate;
    TextAnchorGrouping m_grouping;
    QPointF m_alignment;
    int m_activeWord = -1;
    WordFx m_fx;
    TextFillPass m_pass = TextFillPass::Full;
    int m_layerFrom = 0;
    int m_layerTo = std::numeric_limits<int>::max();
    QRectF m_frameRect;
    std::shared_ptr<const TextGrains> m_grains;
    QList<WordRoleStyle> m_roles;
    QList<Piece> m_pieces;
    QList<SkMatrix> m_matrices;
    double m_strokeWidthPx = 0.0;
    StrokeJoin m_strokeJoin = StrokeJoin::Round;
    double m_strokeMiter = 4.0;
};

quint64 cellNoise(quint64 seed, int cx, int cy, int channel)
{
    quint64 x = seed ^ (quint64(quint32(cx)) << 32) ^ quint64(quint32(cy)) ^ (quint64(channel) << 60);
    x += 0x9e3779b97f4a7c15ull;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    return x ^ (x >> 31);
}

double unitNoise(quint64 seed, int cx, int cy, int channel)
{
    return double(cellNoise(seed, cx, cy, channel) >> 11) * (1.0 / 9007199254740992.0);
}

// Renders the block's rest pose `pitch` times smaller than the layer: a pixel per cell.
bool renderCells(const AnimatedTextPainter &painter, int imageW, int imageH, int pitch, SkBitmap &bitmap)
{
    const int cw = (imageW + pitch - 1) / pitch, ch = (imageH + pitch - 1) / pitch;
    if (!bitmap.tryAllocPixels(SkImageInfo::MakeN32Premul(cw, ch)))
        return false;
    bitmap.eraseColor(SK_ColorTRANSPARENT);
    SkCanvas canvas(bitmap);
    canvas.scale(1.0f / float(pitch), 1.0f / float(pitch));
    painter.paint(canvas);
    return true;
}

// Samples the block's pixels into grains for its particle animation, once per layout and look. The
// grid is the coarsest that keeps the cell count within `count` and the platform budget, so every
// covered pixel belongs to a cell and the cells can hide the whole text.
std::shared_ptr<const TextGrains> grainsFor(const TextPaintRequest &request,
                                            const std::shared_ptr<const BlockGeometry> &geometry, const Bend &bend,
                                            double bleed, int imageW, int imageH)
{
    const textanim::BlockProps &block = request.frame.block;
    const TextAnimParticles &look = block.particles;
    const bool sparkle = look.mode == TextParticleMode::Sparkle;
    const int target = qBound(1, look.count, particles::textParticleCap());
    const textanim::WordTiming &timing = request.timing;
    const bool timed = sparkle && request.timelineUs >= 0 && !timing.isEmpty();
    const TimeUs windowStartUs = request.timelineUs - qRound64(request.timeSec * 1e6);

    // The cells are sampled from the style as it stands at one fixed moment of the slot (its start, or
    // its end for dust, where the text lands), so keyframed colours do not re-sample every frame.
    TextStyle sampleStyle = request.style;
    if (sampleStyle.isAnimated()) {
        const bool dust = look.mode == TextParticleMode::Dust;
        const double at = request.timeSec - block.particleClockSec + (dust ? block.particleSlotSec : 0.0);
        sampleStyle = sampleStyle.resolvedAt(qRound64(qMax(0.0, at) * 1000.0) * 1000);
    }

    quint64 key = qHashMulti(0, request.set->key, text::styleHash(sampleStyle), imageW, imageH,
                             qRound(request.renderScale * 1000.0), int(look.mode), target, look.seed,
                             qRound(look.revealAngle * 100.0), qRound(look.scatter * 1000.0),
                             qRound(block.particleSlotSec * 1000.0));
    if (timed) {
        for (int w = 0; w < timing.startUs.size() && w < timing.endUs.size(); ++w)
            key = qHashMulti(key, timing.startUs.at(w) - windowStartUs, timing.endUs.at(w) - windowStartUs);
    }
    {
        QMutexLocker lock(&g_grainsMutex);
        if (const auto *hit = g_grainsCache.object(key))
            return *hit;
    }

    TextPaintRequest rest = request;
    rest.style = sampleStyle;
    rest.frame = textanim::Frame();
    rest.activeWordIndex = -1;
    rest.fillPass = TextFillPass::Full;
    const AnimatedTextPainter color(QSize(imageW, imageH), 0, rest, geometry, bend, bleed, WordFx());
    rest.fillPass = TextFillPass::GlyphIndex;
    const AnimatedTextPainter index(QSize(imageW, imageH), 0, rest, geometry, bend, bleed, WordFx());

    const QRectF ink = request.set->ink;
    int pitch = qBound(1, int(std::ceil(std::sqrt(qMax(1.0, ink.width() * ink.height()) * 0.45 / target))), 64);
    SkBitmap bitmap;
    SkPixmap pixels;
    int covered = 0;
    for (;;) {
        covered = 0;
        if (!renderCells(color, imageW, imageH, pitch, bitmap) || !bitmap.peekPixels(&pixels))
            return nullptr;
        for (int y = 0; y < pixels.height(); ++y)
            for (int x = 0; x < pixels.width(); ++x)
                covered += SkColorGetA(pixels.getColor(x, y)) > 0;
        if (covered <= target || pitch >= 4096)
            break;
        pitch = qMax(pitch + 1, int(std::ceil(pitch * std::sqrt(double(covered) / target))));
    }

    const int words = [&] {
        int n = 1;
        for (const text::StyledWord &w : request.set->frags)
            n = qMax(n, w.index + 1);
        return n;
    }();
    SkBitmap indexBitmap;
    SkPixmap indexPixels;
    bool haveIndex = false;
    if (sparkle && timed)
        haveIndex = renderCells(index, imageW, imageH, pitch, indexBitmap) && indexBitmap.peekPixels(&indexPixels);

    const double rad = qDegreesToRadians(look.revealAngle);
    const QPointF dir(std::cos(rad), std::sin(rad));
    double lo = std::numeric_limits<double>::max(), hi = std::numeric_limits<double>::lowest();
    for (const QPointF &corner : {ink.topLeft(), ink.topRight(), ink.bottomLeft(), ink.bottomRight()}) {
        const double t = QPointF::dotProduct(corner, dir);
        lo = qMin(lo, t);
        hi = qMax(hi, t);
    }
    const double len = qMax(1.0, hi - lo);
    const quint64 seed = quint64(quint32(look.seed));
    const double scale = request.renderScale;
    const double slot = block.particleSlotSec;

    auto grains = std::make_shared<TextGrains>();
    grains->pitch = pitch;
    particles::TextEmitter &emitter = grains->emitter;
    emitter.mode = look.mode;
    emitter.samples.reserve(size_t(covered));
    std::vector<SkPoint> centres;
    centres.reserve(size_t(covered));
    for (int y = 0; y < pixels.height(); ++y) {
        for (int x = 0; x < pixels.width(); ++x) {
            const SkColor c = pixels.getColor(x, y);
            if (SkColorGetA(c) == 0)
                continue;
            const double cx = (x + 0.5) * pitch - bleed, cy = (y + 0.5) * pitch - bleed;
            const double reach = (QPointF::dotProduct(QPointF(cx, cy), dir) - lo) / len;
            const double u = qBound(0.0, reach + (unitNoise(seed, x, y, 0) - 0.5) * look.scatter, 1.0);
            particles::TextSample sample;
            sample.x = float((cx + (unitNoise(seed, x, y, 1) - 0.5) * pitch) / scale);
            sample.y = float((cy + (unitNoise(seed, x, y, 2) - 0.5) * pitch) / scale);
            sample.rgba = 0xff000000u | (quint32(SkColorGetR(c)) << 16) | (quint32(SkColorGetG(c)) << 8) | quint32(SkColorGetB(c));
            if (look.mode == TextParticleMode::Disintegrate)
                sample.event = float(u * kGrainSpan * slot);
            else if (look.mode == TextParticleMode::Dust)
                sample.event = float((1.0 - kGrainSpan + u * kGrainSpan) * slot);
            if (haveIndex) {
                const SkColor code = indexPixels.getColor(x, y);
                sample.word = quint16(qBound(0, qRound(SkColorGetG(code) / 255.0 * words) - 1, words - 1));
            }
            emitter.samples.push_back(sample);
            centres.push_back(SkPoint::Make(float(cx), float(cy)));
        }
    }
    if (timed) {
        for (int w = 0; w < timing.startUs.size() && w < timing.endUs.size(); ++w) {
            emitter.wordStart.push_back(float(usToSeconds(timing.startUs.at(w) - windowStartUs)));
            emitter.wordEnd.push_back(float(usToSeconds(timing.endUs.at(w) - windowStartUs)));
        }
    }
    emitter.finalize();
    grains->cells.reserve(centres.size());
    for (const int i : emitter.order)
        grains->cells.push_back(centres[size_t(i)]);

    std::shared_ptr<const TextGrains> shared = std::move(grains);
    QMutexLocker lock(&g_grainsMutex);
    g_grainsCache.insert(key, new std::shared_ptr<const TextGrains>(shared), qMax(1, int(shared->cells.size() / 64)));
    return shared;
}

// Selection, preedit underline and caret over a laid-out block; see TextEditPaintRequest.
class TextEditPainter final : public VectorPainter
{
public:
    TextEditPainter(QSize size, double bleed, const TextEditPaintRequest &request, QList<QRectF> selection,
                    QList<QRectF> preedit, QRectF caret, double emPx)
        : m_size(size), m_bleed(bleed), m_request(request), m_selection(std::move(selection)),
          m_preedit(std::move(preedit)), m_caret(caret), m_emPx(emPx)
    {
        m_request.set.reset();
    }

    QSize size() const override { return m_size; }
    quint64 cacheKey() const override { return 0; }

    void paint(SkCanvas &canvas) const override
    {
        canvas.translate(float(m_bleed), float(m_bleed));
        const double scale = m_request.renderScale;
        SkPaint paint;
        paint.setAntiAlias(true);

        QColor selectionColor = m_request.selectionColor;
        if (!selectionColor.isValid())
            selectionColor = QColor(0x3D, 0x7C, 0xFF, 89);
        paint.setColor(toSkColor(selectionColor));
        for (const QRectF &rect : m_selection)
            canvas.drawRect(toSkRect(rect), paint);

        QColor caretColor = m_request.caretColor.isValid() ? m_request.caretColor : QColor(Qt::white);
        if (!m_preedit.isEmpty()) {
            const double thickness = qMax(1.5, qMax(2.0 * scale, 0.04 * m_emPx) * 0.5);
            paint.setColor(toSkColor(caretColor));
            for (const QRectF &rect : m_preedit)
                canvas.drawRect(toSkRect(QRectF(rect.left(), rect.bottom() - thickness * 2.0, rect.width(), thickness)),
                                paint);
        }

        if (m_request.cursor >= 0 && m_caret.height() > 0.0) {
            // Never thinner than a device pixel and a half, whatever the preview scale.
            const double width = qMax(1.5, qMax(2.0 * scale, 0.06 * m_emPx));
            const QRectF bar(m_caret.x() - width * 0.5, m_caret.y(), width, m_caret.height());
            paint.setColor(SkColorSetARGB(160, 0, 0, 0));
            canvas.drawRect(toSkRect(bar.adjusted(-1.0, -1.0, 1.0, 1.0)), paint);
            paint.setColor(toSkColor(caretColor));
            canvas.drawRect(toSkRect(bar), paint);
        }
    }

private:
    QSize m_size;
    double m_bleed;
    TextEditPaintRequest m_request;
    QList<QRectF> m_selection;
    QList<QRectF> m_preedit;
    QRectF m_caret;
    double m_emPx;
};

} // namespace

TextPainterResult makeTextEditPainter(const TextEditPaintRequest &request)
{
    if (!request.set || !request.set->paragraph || request.layoutRect.width() < 1.0 || request.layoutRect.height() < 1.0)
        return {};
    const text::FragmentSet &set = *request.set;
    QList<QRectF> selection;
    if (request.selStart >= 0 && request.selEnd >= 0 && request.selStart != request.selEnd)
        selection = text::selectionRects(set, request.selStart, request.selEnd);
    QList<QRectF> preedit;
    if (request.preeditStart >= 0 && request.preeditLength > 0)
        preedit = text::selectionRects(set, request.preeditStart, request.preeditStart + request.preeditLength);
    const QRectF caret = request.cursor >= 0 ? text::caretRect(set, request.cursor) : QRectF();

    // The decorations may sit outside the layout rect (an overflowing line, a caret at its edge),
    // so the image grows to hold them.
    const QRectF box(0.0, 0.0, request.layoutRect.width(), request.layoutRect.height());
    QRectF reach = box;
    for (const QRectF &rect : selection)
        reach = reach.united(rect);
    for (const QRectF &rect : preedit)
        reach = reach.united(rect);
    if (!caret.isNull() || caret.height() > 0.0)
        reach = reach.united(caret);
    const double emPx = set.paragraph->emPx;
    const double bleed = std::ceil(qMax(qMax(-reach.left(), reach.right() - box.width()),
                                        qMax(-reach.top(), reach.bottom() - box.height()))
                                   + qMax(2.0 * request.renderScale, 0.06 * emPx) + 3.0);
    const int imageW = qMax(1, qRound(box.width() + bleed * 2.0));
    const int imageH = qMax(1, qRound(box.height() + bleed * 2.0));

    TextPainterResult result;
    result.rect = QRectF(request.layoutRect.x() - bleed, request.layoutRect.y() - bleed, imageW, imageH);
    result.painter = std::make_shared<TextEditPainter>(QSize(imageW, imageH), bleed, request, std::move(selection),
                                                       std::move(preedit), caret, emPx);
    return result;
}

TextPainterResult makeTextPainter(const TextPaintRequest &request)
{
    if (!request.set || request.set->frags.isEmpty() || request.layoutRect.width() < 1.0
        || request.layoutRect.height() < 1.0)
        return {};
    const TextStyle &style = request.style;
    const double scale = request.renderScale;

    // The static bleed plus how far the animators can throw a fragment: the image size must not
    // depend on time, or the hold-phase cache key would.
    double maxCell = 0.0;
    double maxWordScale = 1.0;
    int lines = 1;
    bool anyEmoji = false;
    for (const text::StyledWord &w : request.set->frags) {
        anyEmoji = anyEmoji || w.colour;
        maxCell = qMax(maxCell, qMax(w.cellRect.width(), w.cellRect.height()));
        lines = qMax(lines, w.line + 1);
        maxWordScale = qMax(maxWordScale, w.scale);
    }
    const textanim::Bounds &env = request.envelope;
    const double rotationPad = env.maxRotationDeg > 0.0 ? maxCell * 0.5 : 0.0;
    const double envelope = qMax(env.maxDx, env.maxDy) + env.maxBlurPx * 2.0 + (env.maxScale - 1.0) * maxCell * 0.5
                            + rotationPad + env.maxTrackingPx * lines * 0.5 + (anyEmoji ? maxCell * 0.1 : 0.0)
                            + env.maxGrow * qMax(request.layoutRect.width(), request.layoutRect.height()) * 0.5
                            + env.maxExtraPx;
    double bleed = (text::bleedFor(style) + style.pixelSize * (maxWordScale - 1.0)) * scale + envelope;
    // Under a tight line height the last line's descenders hang below the block the layout measured.
    if (const auto &paragraph = request.set->paragraph; paragraph && !paragraph->lineBaseline.isEmpty()) {
        bleed += qMax(0.0, paragraph->lineBaseline.last() + paragraph->lineDescent.last()
                               - (paragraph->blockTop + paragraph->naturalHeight));
    }
    bleed += qMax(qAbs(request.frameBackgroundOffset.x()), qAbs(request.frameBackgroundOffset.y()));
    const double worldScale = request.worldScale > 0.0 ? request.worldScale : scale;
    bool longShadow = false;
    for (const TextShadingLayer &layer : style.layers) {
        if (!layer.enabled || layer.kind != TextLayerKind::Extrude || !layer.extrudeLong)
            continue;
        longShadow = true;
        // A fixed canvas length is longer in the raster when the host shrinks it.
        const double reach = layer.width * worldScale / qBound(0.05, request.frame.block.scale, 1.0);
        bleed += qMax(0.0, reach - layer.width * scale);
        break;
    }
    bleed = std::ceil(bleed) + 2.0;
    const int imageW = qMax(1, qRound(request.layoutRect.width() + bleed * 2.0));
    const int imageH = qMax(1, qRound(request.layoutRect.height() + bleed * 2.0));

    TextPainterResult result;
    result.rect = QRectF(request.layoutRect.x() - bleed, request.layoutRect.y() - bleed, imageW, imageH);
    result.block = request.frame.block;

    std::shared_ptr<const BlockGeometry> geometry = geometryFor(*request.set);
    const Bend bend = bendFor(request.set->frags, style, scale);

    const WordFx fx = wordFxFor(request);
    std::shared_ptr<const TextGrains> grains;
    if (request.frame.block.particles.enabled)
        grains = grainsFor(request, geometry, bend, bleed, imageW, imageH);
    const bool cacheable = request.frame.isStatic && !style.isAnimated() && !timeDrivenPaint(style);
    const int activeWord = style.accent.rule == WordAccentRule::Karaoke ? request.activeWordIndex : -1;
    const auto keyFor = [&](const TextPaintRequest &r) {
        return cacheable ? qHashMulti(request.set->key, text::styleHash(style), imageW, imageH, qRound(scale * 1000.0),
                                      request.frame.poseHash, activeWord, fx.hash, static_cast<int>(r.fillPass),
                                      r.frameBackgroundOffset.x(), r.frameBackgroundOffset.y(),
                                      longShadow ? qRound(worldScale * 1000.0) : 0,
                                      longShadow ? qRound(request.clipRotationDeg * 100.0) : 0, r.layerFrom, r.layerTo)
                         : 0;
    };
    const auto paintFor = [&](const TextPaintRequest &r) {
        return std::make_shared<AnimatedTextPainter>(QSize(imageW, imageH), keyFor(r), r, geometry, bend, bleed, fx, grains);
    };
    const QList<int> videoLayers = request.fillPass == TextFillPass::SkipVideoFill ? videoFillLayerIndices(style.layers) : QList<int>();
    TextPaintRequest below = request;
    if (!videoLayers.isEmpty())
        below.layerTo = qMin(below.layerTo, videoLayers.first());
    result.painter = paintFor(below);
    for (int k = 0; k < videoLayers.size(); ++k) {
        TextVideoFillStep step;
        step.layer = videoLayers.at(k);
        TextPaintRequest matte = request;
        matte.fillPass = TextFillPass::VideoFillMatte;
        matte.layerFrom = step.layer;
        matte.layerTo = step.layer + 1;
        step.matte = paintFor(matte);
        TextPaintRequest above = request;
        above.layerFrom = step.layer + 1;
        above.layerTo = k + 1 < videoLayers.size() ? videoLayers.at(k + 1) : request.layerTo;
        bool plain = false;
        for (int l = above.layerFrom; l < above.layerTo && l < style.layers.size(); ++l)
            plain = plain || (style.layers.at(l).enabled && style.layers.at(l).opacity > 0.0);
        if (plain)
            step.above = paintFor(above);
        result.fillSteps.append(std::move(step));
    }
    if (!videoLayers.isEmpty())
        result.fillBox = request.set->ink.translated(bleed, bleed);
    if (request.wantGlyphIndex) {
        TextPaintRequest index = request;
        index.fillPass = TextFillPass::GlyphIndex;
        result.glyphIndex = std::make_shared<AnimatedTextPainter>(QSize(imageW, imageH), keyFor(index), index,
                                                                  std::move(geometry), bend, bleed, fx, grains);
        result.glyphCounts.glyphs = int(request.set->frags.size());
        for (const text::StyledWord &w : request.set->frags) {
            result.glyphCounts.words = qMax(result.glyphCounts.words, w.index + 1);
            result.glyphCounts.lines = qMax(result.glyphCounts.lines, w.line + 1);
        }
    }
    return result;
}

void textPieceRows(const TextPaintRequest &request, QMatrix4x4 *out)
{
    const QList<text::StyledWord> &frags = request.set->frags;
    const int count = int(frags.size());
    thread_local std::vector<SkMatrix> scratch;
    scratch.resize(size_t(count));

    const TextStyle &style = request.style;
    const bool followsSpeech = style.accent.rule == WordAccentRule::Karaoke && request.activeWordIndex >= 0;
    const Bend bend = bendFor(frags, style, request.renderScale);
    PieceMotion motion;
    motion.props = &request.frame.props;
    motion.grouping = request.anchorGrouping;
    motion.alignment = request.anchorAlignment;
    motion.ink = request.set->ink;
    motion.bend = &bend;
    motion.activeWord = followsSpeech ? request.activeWordIndex : -1;
    motion.activeScale = textRoleStyle(style, kRoleActive).scale;
    computePieceMatrices(
        count,
        [&frags](int i) {
            const text::StyledWord &w = frags.at(i);
            return PieceBox{w.cellRect, w.baselineY, w.line, w.index, w.role, w.colour};
        },
        motion, scratch.data());

    for (int i = 0; i < count; ++i) {
        const textanim::FragmentProps *p = i < request.frame.props.size() ? &request.frame.props.at(i) : nullptr;
        if (p && (p->hidden || p->opacity <= 0.001)) {
            out[i] = QMatrix4x4(0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 1.f);
            continue;
        }
        const SkMatrix &m = scratch[size_t(i)];
        out[i] = QMatrix4x4(m.getScaleX(), -m.getSkewX(), 0.f, m.getTranslateX(),
                            -m.getSkewY(), m.getScaleY(), 0.f, -m.getTranslateY(),
                            0.f, 0.f, 1.f, 0.f,
                            0.f, 0.f, 0.f, 1.f);
    }
}

TextPainterResult makeTextPainter(const Clip &clip, const QString &text, const QRectF &layoutRect,
                                  double renderScale, int activeWordIndex, TimeUs clipTimeUs, TextFillPass fillPass,
                                  bool glyphIndex)
{
    if (text.isEmpty())
        return {};
    const TimeUs window = clip.timelineDuration > 0 ? clip.timelineDuration : secondsToUs(3.0);
    const TimeUs t = clipTimeUs < 0 ? window / 2 : clipTimeUs;
    TextPaintRequest request;
    request.style = clip.textStyle.isAnimated() ? clip.textStyle.resolvedAt(t) : clip.textStyle;
    const ResolvedTextAnimation anim = resolveTextAnimation(request.style.animation);
    request.set = text::fragmentsFor(text, request.style, layoutRect.width(), layoutRect.height(), renderScale,
                                     glyphIndex ? text::WordSplit::Characters : text::splitFor(anim.resolved, request.style),
                                     text::wordMarksFromRoles(clip.textWordRoles));
    request.wantGlyphIndex = glyphIndex;
    request.activeWordIndex = activeWordIndex;
    if (!request.set || request.set->frags.isEmpty())
        return {};
    // A card has no cue behind it: the words share the window evenly, shifted so the shown active word
    // is half way through its own time.
    textanim::WordTiming timing;
    const QList<std::pair<TimeUs, TimeUs>> times = cueWordTimes(text, 0, window);
    TimeUs shift = 0;
    if (activeWordIndex >= 0 && activeWordIndex < times.size())
        shift = t - (times.at(activeWordIndex).first + times.at(activeWordIndex).second) / 2;
    for (const auto &span : times) {
        timing.startUs.append(span.first + shift);
        timing.endUs.append(span.second + shift);
    }
    const textanim::EvalContext ctx =
        text::evalContextFor(request.style, layoutRect, renderScale, 0, window, t, activeWordIndex, timing);
    request.frame = text::evaluateTextFrame(request.style, anim.set, anim.resolved, *request.set, ctx,
                                            request.style.accent.rule == WordAccentRule::Karaoke ? activeWordIndex : -1,
                                            &request.envelope);
    request.timing = timing;
    request.timelineUs = t;
    request.layoutRect = layoutRect;
    request.renderScale = renderScale;
    request.timeSec = usToSeconds(t);
    request.fillPass = fillPass;
    request.anchorGrouping = anim.set.anchorGrouping;
    request.anchorAlignment = anim.set.anchorAlignment;
    return makeTextPainter(request);
}

int textGrainsCacheCount()
{
    QMutexLocker lock(&g_grainsMutex);
    return static_cast<int>(g_grainsCache.count());
}

void clearTextGeometryCache()
{
    QMutexLocker lock(&g_geometryMutex);
    g_geometryCache.clear();
    {
        QMutexLocker grainsLock(&g_grainsMutex);
        g_grainsCache.clear();
    }
    clearTextEffectCaches();
}

} // namespace drift::skia
