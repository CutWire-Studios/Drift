#include "core/text/animation/TextAnimator.h"

#include "core/text/TextJson.h"

#include "core/animation/Easing.h"
#include "core/base/Bezier.h"
#include "core/text/animation/TextParamSpec.h"

#include <QEasingCurve>
#include <QHash>
#include <QJsonDocument>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <limits>

namespace drift {

QString textAnimOrderToString(TextAnimOrder order)
{
    return json::enumName(order);
}

TextAnimOrder textAnimOrderFromString(const QString &order)
{
    return json::enumFromName<TextAnimOrder>(order).value_or(TextAnimOrder::Forward);
}

QString textEaseKindToString(TextEaseKind kind)
{
    return json::enumName(kind);
}

TextEaseKind textEaseKindFromString(const QString &kind)
{
    return json::enumFromName<TextEaseKind>(kind).value_or(TextEaseKind::EaseOut);
}

namespace {

double clamp01(double v)
{
    return std::min(1.0, std::max(0.0, v));
}

} // namespace

double TextEaseSpec::value(double t) const
{
    t = clamp01(t);
    switch (kind) {
    case TextEaseKind::Linear:
        return t;
    case TextEaseKind::EaseIn:
        return QEasingCurve(QEasingCurve::InCubic).valueForProgress(t);
    case TextEaseKind::EaseOut:
        return QEasingCurve(QEasingCurve::OutCubic).valueForProgress(t);
    case TextEaseKind::EaseInOut:
        return QEasingCurve(QEasingCurve::InOutQuad).valueForProgress(t);
    case TextEaseKind::Back:
        return QEasingCurve(QEasingCurve::OutBack).valueForProgress(t);
    case TextEaseKind::Bounce:
        return QEasingCurve(QEasingCurve::OutBounce).valueForProgress(t);
    case TextEaseKind::Smooth:
        return t * t * (3.0 - 2.0 * t);
    case TextEaseKind::Bezier:
        return textanim::unitCubic(c1, c2, t);
    }
    return t;
}

double TextAnimParam::at(double progress) const
{
    if (curve.isEmpty())
        return value;
    return curve.evaluateAt(static_cast<TimeUs>(clamp01(progress) * kProgressScale));
}

double TextAnimParam::maxAbs() const
{
    if (curve.isEmpty())
        return std::abs(value);
    double m = 0.0;
    for (const auto &key : curve.keyframes())
        m = std::max(m, std::abs(key.value));
    return m;
}

namespace textanim {

double unitCubic(const QPointF &c1, const QPointF &c2, double x)
{
    x = clamp01(x);
    if (qFuzzyIsNull(c1.x()) && qFuzzyIsNull(c1.y()) && qFuzzyCompare(c2.x(), 1.0)
        && qFuzzyCompare(c2.y(), 1.0))
        return x;
    // Control x is pinned inside the unit interval so the curve stays single-valued in x.
    const double x1 = clamp01(c1.x());
    const double x2 = clamp01(c2.x());
    const double s = bezierParameterForX(0.0, x1, x2, 1.0, x);
    return cubicBezier(0.0, c1.y(), c2.y(), 1.0, s);
}

namespace {

// Skottie's selector shapes as a signal generator: edges e0/e1 and a cubic ramp of size crs,
// with an optional nonlinear ramp mapper (Round / Smooth).
struct ShapeInfo
{
    QPointF ctrl0;
    QPointF ctrl1;
    double e0;
    double e1;
    double crs;
};

const ShapeInfo &shapeInfo(TextSelectorShape shape)
{
    static const ShapeInfo table[] = {
        {{0, 0}, {1, 1}, 0.0, 1.0, 0.0},                                          // Square
        {{0, 0}, {1, 1}, 0.0, std::numeric_limits<double>::infinity(), 1.0},      // RampUp
        {{0, 0}, {1, 1}, -std::numeric_limits<double>::infinity(), 1.0, 1.0},     // RampDown
        {{0, 0}, {1, 1}, 0.0, 1.0, 0.5},                                          // Triangle
        {{0, 0.5}, {0.5, 1}, 0.0, 1.0, 0.5},                                      // Round
        {{0.5, 0}, {0.5, 1}, 0.0, 1.0, 0.5},                                      // Smooth
    };
    return table[static_cast<int>(shape)];
}

QPointF easeVec(double ease)
{
    return ease < 0 ? QPointF(0.0, -ease) : QPointF(ease, 0.0);
}

double pin(double v, double lo, double hi)
{
    return std::min(hi, std::max(lo, v));
}

double combineCoverage(TextSelectorMode mode, double current, double amount)
{
    switch (mode) {
    case TextSelectorMode::Add:
        return pin(current + amount, -1.0, 1.0);
    case TextSelectorMode::Subtract:
        return pin(current - amount, -1.0, 1.0);
    case TextSelectorMode::Intersect:
        return current * amount;
    case TextSelectorMode::Min:
        return std::min(current, amount);
    case TextSelectorMode::Max:
        return std::max(current, amount);
    case TextSelectorMode::Difference:
        return std::abs(current - amount);
    }
    return current;
}

// Deterministic 0..1 hash for noise and random order.
double hash01(quint32 a, quint32 b)
{
    quint32 h = a * 2654435761u;
    h ^= b + 0x9e3779b9u + (h << 6) + (h >> 2);
    h ^= h >> 15;
    h *= 0x85ebca6bu;
    h ^= h >> 13;
    return (h & 0xffffffu) / double(0xffffff);
}

double waveValue(TextWiggleWave wave, double phase, double slot, quint32 seed)
{
    switch (wave) {
    case TextWiggleWave::Sine:
        return std::sin(phase);
    case TextWiggleWave::Triangle:
        return 2.0 / M_PI * std::asin(std::sin(phase));
    case TextWiggleWave::Noise: {
        // Value noise along the phase axis, one lane per fragment slot.
        const double x = phase / (2.0 * M_PI);
        const double f = std::floor(x);
        const double u = x - f;
        const quint32 lane = static_cast<quint32>(std::lround(slot * 1000.0)) ^ seed;
        const double a = hash01(static_cast<quint32>(static_cast<qint64>(f)), lane);
        const double b = hash01(static_cast<quint32>(static_cast<qint64>(f) + 1), lane);
        const double s = u * u * (3.0 - 2.0 * u);
        return (a + (b - a) * s) * 2.0 - 1.0;
    }
    }
    return 0.0;
}

double wiggleCoverage(const TextRangeSelector &sel, double slot, double elapsedSec)
{
    const double phase = 2.0 * M_PI * (sel.frequencyHz * elapsedSec + sel.temporalPhaseDeg / 360.0)
                       + qDegreesToRadians(sel.spatialPhaseDeg) * slot;
    const double w = waveValue(sel.wave, phase, slot, sel.seed);
    const double lo = sel.minAmount / 100.0;
    const double hi = sel.maxAmount / 100.0;
    return lo + (hi - lo) * (0.5 + 0.5 * w);
}

struct DomainRef
{
    int index = 0;
    int size = 1;
};

DomainRef domainRef(TextSelectorDomain domain, const FragmentInfo &frag, const Domains &domains)
{
    switch (domain) {
    case TextSelectorDomain::All:
        return {0, 1};
    case TextSelectorDomain::Chars:
        return {frag.charIndex, domains.chars};
    case TextSelectorDomain::CharsExcludingSpaces:
        return {frag.nonSpaceIndex, domains.nonSpaceChars};
    case TextSelectorDomain::Words:
        return {frag.wordIndex, domains.words};
    case TextSelectorDomain::Lines:
        return {frag.lineIndex, domains.lines};
    }
    return {0, 1};
}

int domainSize(TextSelectorDomain domain, const Domains &domains)
{
    switch (domain) {
    case TextSelectorDomain::All:
        return 1;
    case TextSelectorDomain::Chars:
        return domains.chars;
    case TextSelectorDomain::CharsExcludingSpaces:
        return domains.nonSpaceChars;
    case TextSelectorDomain::Words:
        return domains.words;
    case TextSelectorDomain::Lines:
        return domains.lines;
    }
    return 1;
}

bool isBlockAnimator(const TextAnimator &animator)
{
    for (const TextRangeSelector &sel : animator.selectors)
        if (sel.domain != TextSelectorDomain::All)
            return false;
    return true;
}

// Time-side state of one slot for this frame.
struct SlotTime
{
    bool active = false;
    bool isOut = false;
    bool timeDriven = false; // loops never settle
    double progress = 0.0;
    TimeUs staggerElapsedUs = 0; // In: since the origin; Out: until the end
    double elapsedSec = 0.0;     // for wiggles
    TimeUs durationUs = 0;
};

TimeUs derivedSlotDuration(const TextAnimationSlot &slot, const QList<TextAnimator> &animators,
                           const Domains &domains)
{
    if (slot.durationUs > 0)
        return slot.durationUs;
    TimeUs longest = 0;
    for (const TextAnimator &a : animators) {
        if (!a.enabled)
            continue;
        for (const TextRangeSelector &sel : a.selectors) {
            if (sel.driver != TextSelectorDriver::Stagger)
                continue;
            const double maxSlot = maxReindex(domainSize(sel.domain, domains), sel.order);
            longest = std::max(longest, static_cast<TimeUs>(maxSlot * static_cast<double>(sel.staggerUs)) + sel.durationUs);
        }
    }
    return longest > 0 ? longest : 400000;
}

SlotTime slotTimeFor(TextAnimSlotKind kind, const TextAnimationSlot &slot,
                     const QList<TextAnimator> &animators, const Domains &domains,
                     const EvalContext &ctx)
{
    SlotTime st;
    if (!slot.enabled || animators.isEmpty())
        return st;
    st.active = true;
    const TimeUs start = ctx.windowStartUs;
    const TimeUs end = ctx.windowStartUs + ctx.windowDurationUs;
    const TimeUs t = ctx.timelineUs;
    st.durationUs = derivedSlotDuration(slot, animators, domains);
    switch (kind) {
    case TextAnimSlotKind::In: {
        const TimeUs elapsed = t - start - slot.delayUs;
        st.staggerElapsedUs = elapsed;
        st.progress = clamp01(static_cast<double>(elapsed) / static_cast<double>(st.durationUs));
        st.elapsedSec = usToSeconds(std::max<TimeUs>(0, t - start));
        break;
    }
    case TextAnimSlotKind::Out: {
        const TimeUs remaining = end - slot.delayUs - t;
        st.isOut = true;
        st.staggerElapsedUs = remaining;
        st.progress = clamp01(1.0 - static_cast<double>(remaining) / static_cast<double>(st.durationUs));
        st.elapsedSec = usToSeconds(std::max<TimeUs>(0, t - start));
        break;
    }
    case TextAnimSlotKind::Loop: {
        const TimeUs elapsed = std::max<TimeUs>(0, t - start);
        st.timeDriven = true;
        st.staggerElapsedUs = elapsed;
        st.elapsedSec = usToSeconds(elapsed);
        if (slot.periodUs > 0)
            st.progress = static_cast<double>(elapsed % slot.periodUs) / static_cast<double>(slot.periodUs);
        else if (ctx.windowDurationUs > 0)
            st.progress = clamp01(static_cast<double>(elapsed) / static_cast<double>(ctx.windowDurationUs));
        break;
    }
    }
    return st;
}

double selectorCoverage(const TextRangeSelector &sel, const FragmentInfo &frag, const Domains &domains,
                        const SlotTime &st, const EvalContext &ctx)
{
    const DomainRef d = domainRef(sel.domain, frag, domains);
    switch (sel.driver) {
    case TextSelectorDriver::Curves:
        return rangeSelectorCoverage(sel, d.index, d.size, st.progress);
    case TextSelectorDriver::Stagger: {
        double slot = reindexForOrder(d.index, d.size, sel.order, sel.seed);
        if (st.isOut)
            slot = maxReindex(d.size, sel.order) - slot;
        return staggerCoverage(sel, slot, st.staggerElapsedUs);
    }
    case TextSelectorDriver::Wiggle:
        return wiggleCoverage(sel, d.index, st.elapsedSec);
    case TextSelectorDriver::Karaoke:
        return karaokeCoverage(sel, frag.wordIndex, ctx);
    }
    return 0.0;
}

double resolveLength(double v, TextLengthUnit unit, bool horizontal, double maxPx, const EvalContext &ctx)
{
    double r = 0.0;
    switch (unit) {
    case TextLengthUnit::Px:
        r = v * ctx.renderScale;
        break;
    case TextLengthUnit::Em:
        r = v * ctx.emPx;
        break;
    case TextLengthUnit::Box:
        r = v * (horizontal ? ctx.boxWidthPx : ctx.boxHeightPx);
        break;
    }
    if (maxPx > 0.0) {
        const double cap = maxPx * ctx.renderScale;
        r = std::max(-cap, std::min(cap, r));
    }
    return r;
}

double lerp(double a, double b, double t)
{
    return a + (b - a) * t;
}

QColor lerpColor(const QColor &a, const QColor &b, double t)
{
    return QColor::fromRgbF(static_cast<float>(lerp(a.redF(), b.redF(), t)), static_cast<float>(lerp(a.greenF(), b.greenF(), t)),
                            static_cast<float>(lerp(a.blueF(), b.blueF(), t)), static_cast<float>(lerp(a.alphaF(), b.alphaF(), t)));
}

// The props that stay per fragment even for a whole-block animator.
void applyFragmentProps(const TextAnimatorProps &p, double a, double progress, FragmentProps &out,
                        const EvalContext &ctx, bool includeMotion, int seed)
{
    const double ap = std::max(a, 0.0);
    if (includeMotion) {
        out.dx += resolveLength(p.position.x.at(progress), p.position.unit, true, p.position.maxPx, ctx) * a;
        out.dy += resolveLength(p.position.y.at(progress), p.position.unit, false, p.position.maxPx, ctx) * a;
        out.rotation += p.rotation.at(progress) * a;
        out.scaleX *= 1.0 + (p.scaleX.at(progress) / 100.0 - 1.0) * a;
        out.scaleY *= 1.0 + (p.scaleY.at(progress) / 100.0 - 1.0) * a;
        out.blurPx += p.blur.at(progress) * ctx.renderScale * a;
        if (p.hasOpacity)
            out.opacity = lerp(out.opacity, p.opacity.at(progress) / 100.0, ap);
        if (p.wipe.enabled) {
            const double revealed = 1.0 - clamp01(a);
            out.wipeProgress = out.wipeProgress < 0.0 ? revealed : std::min(out.wipeProgress, revealed);
            out.wipeAngle = p.wipe.angleDeg;
            out.wipeSoftness = p.wipe.softness;
        }
        if (p.scramble.enabled && a > 0.0)
            out.scrambleCp = scrambleGlyph(p.scramble, seed, ctx.timelineUs);
    }
    out.skew += p.skew.at(progress) * a;
    out.tracking += resolveLength(p.tracking.at(progress), p.trackingUnit, true, 0.0, ctx) * a;
    out.lineSpacing += p.lineSpacing.at(progress) * ctx.renderScale * a;
    out.strokeWidthDelta += p.strokeWidth.at(progress) * ctx.renderScale * a;
    if (p.hasFillOpacity)
        out.fillOpacity = lerp(out.fillOpacity, p.fillOpacity.at(progress) / 100.0, ap);
    if (p.hasStrokeOpacity)
        out.strokeOpacity = lerp(out.strokeOpacity, p.strokeOpacity.at(progress) / 100.0, ap);
    if (p.hasGlow)
        out.glow = std::max(0.0, lerp(out.glow, p.glow.at(progress) / 100.0, ap));
    if (p.hasFillColor && p.fillColor.isValid())
        out.fillColor = lerpColor(out.fillColor.value_or(ctx.baseFillColor), p.fillColor, ap);
    if (p.hasStrokeColor && p.strokeColor.isValid())
        out.strokeColor = lerpColor(out.strokeColor.value_or(ctx.baseStrokeColor), p.strokeColor, ap);
}

void applyBlockProps(const TextAnimatorProps &p, double a, double progress, BlockProps &out,
                     const EvalContext &ctx)
{
    const double ap = std::max(a, 0.0);
    out.dx += resolveLength(p.position.x.at(progress), p.position.unit, true, p.position.maxPx, ctx) * a;
    out.dy += resolveLength(p.position.y.at(progress), p.position.unit, false, p.position.maxPx, ctx) * a;
    out.rotation += p.rotation.at(progress) * a;
    out.scale *= 1.0 + (p.scaleX.at(progress) / 100.0 - 1.0) * a;
    out.blurPx += p.blur.at(progress) * ctx.renderScale * a;
    if (p.hasOpacity)
        out.opacity = lerp(out.opacity, p.opacity.at(progress) / 100.0, ap);
    if (p.wipe.enabled) {
        const double revealed = 1.0 - clamp01(a);
        out.wipeProgress = out.wipeProgress < 0.0 ? revealed : std::min(out.wipeProgress, revealed);
        out.wipeAngle = p.wipe.angleDeg;
        out.wipeSoftness = p.wipe.softness;
    }
    if (p.slice.enabled) {
        const double revealed = 1.0 - clamp01(a);
        if (revealed < 1.0) {
            out.sliceProgress = out.sliceProgress < 0.0 ? revealed : std::min(out.sliceProgress, revealed);
            out.sliceCount = std::max(1, p.slice.count);
            out.sliceAngle = p.slice.angleDeg;
            out.sliceOffsetPx = p.slice.offsetPx * ctx.renderScale;
        }
    }
    if (p.echo.enabled) {
        out.echoAmount = std::max(out.echoAmount, clamp01(a));
        out.echo = p.echo;
    }
}

// Skottie's line adjustment: tracking is split into a |before| and |after| half per fragment,
// the line's total shifts everything by the alignment factor so a centred line grows both ways,
// and line spacing accumulates downwards as a per-line average. Collapsed (hidden) fragments
// give back their advance so the visible run re-centres.
void applyLineAdjustments(const QList<FragmentInfo> &fragments, bool collapseHidden, double alignFactor,
                          QList<FragmentProps> &props)
{
    const qsizetype n = fragments.size();
    qsizetype first = 0;
    double lineOffsetY = 0.0;
    bool firstLine = true;
    while (first < n) {
        qsizetype last = first;
        while (last + 1 < n && fragments[last + 1].lineIndex == fragments[first].lineIndex)
            ++last;
        const qsizetype count = last - first + 1;

        double totalTracking = 0.0;
        double totalSpacing = 0.0;
        QList<double> before(count), after(count);
        for (qsizetype i = first; i <= last; ++i) {
            const FragmentProps &p = props[i];
            const qsizetype k = i - first;
            if (collapseHidden && p.hidden) {
                before[k] = 0.0;
                after[k] = -fragments[i].advance;
            } else {
                before[k] = i > first ? p.tracking * 0.5 : 0.0;
                after[k] = i < last ? p.tracking * 0.5 : 0.0;
            }
            totalTracking += before[k] + after[k];
            totalSpacing += p.lineSpacing;
        }
        const double alignOffset = -totalTracking * alignFactor;
        if (!firstLine && count > 0)
            lineOffsetY += totalSpacing / static_cast<double>(count);
        firstLine = false;

        double acc = 0.0;
        for (qsizetype i = first; i <= last; ++i) {
            const qsizetype k = i - first;
            props[i].dx += alignOffset + acc + before[k];
            props[i].dy += lineOffsetY;
            acc += before[k] + after[k];
        }
        first = last + 1;
    }
}

bool isIdentity(const FragmentProps &p)
{
    return qFuzzyIsNull(p.dx) && qFuzzyIsNull(p.dy) && qFuzzyCompare(p.scaleX, 1.0)
        && qFuzzyCompare(p.scaleY, 1.0) && qFuzzyIsNull(p.rotation) && qFuzzyIsNull(p.skew)
        && qFuzzyCompare(p.opacity, 1.0) && qFuzzyCompare(p.fillOpacity, 1.0)
        && qFuzzyCompare(p.strokeOpacity, 1.0) && qFuzzyCompare(p.glow, 1.0) && qFuzzyIsNull(p.blurPx)
        && qFuzzyIsNull(p.strokeWidthDelta) && !p.fillColor && !p.strokeColor && p.wipeProgress < 0.0 && p.scrambleCp == 0;
}

bool isIdentity(const BlockProps &b)
{
    return qFuzzyIsNull(b.dx) && qFuzzyIsNull(b.dy) && qFuzzyCompare(b.scale, 1.0)
        && qFuzzyIsNull(b.rotation) && qFuzzyCompare(b.opacity, 1.0) && qFuzzyIsNull(b.blurPx)
        && b.wipeProgress < 0.0 && b.sliceProgress < 0.0 && b.echoAmount <= 0.0 && !b.particles.enabled;
}

qint64 q(double v)
{
    return std::llround(v * 1000.0);
}

quint64 poseHashOf(const Frame &frame)
{
    quint64 h = qHashMulti(0, q(frame.block.dx), q(frame.block.dy), q(frame.block.scale),
                           q(frame.block.rotation), q(frame.block.opacity), q(frame.block.blurPx),
                           q(frame.block.wipeProgress), q(frame.block.sliceProgress), q(frame.block.echoAmount));
    for (const FragmentProps &p : frame.props) {
        h = qHashMulti(h, q(p.dx), q(p.dy), q(p.scaleX), q(p.scaleY), q(p.rotation), q(p.skew),
                       q(p.opacity), q(p.fillOpacity), q(p.strokeOpacity), q(p.glow), q(p.blurPx),
                       q(p.strokeWidthDelta), q(p.wipeProgress), quint32(p.scrambleCp),
                       p.fillColor ? p.fillColor->rgba() : 0u, p.strokeColor ? p.strokeColor->rgba() : 0u);
    }
    return h;
}

bool hasStepStagger(const QList<TextAnimator> &animators)
{
    for (const TextAnimator &a : animators)
        for (const TextRangeSelector &sel : a.selectors)
            if (sel.driver == TextSelectorDriver::Stagger && sel.durationUs <= 0)
                return true;
    return false;
}

CaretState caretFor(const TextAnimationSet &set, const ResolvedSlots &resolved, const SlotTime &in,
                    const SlotTime &out, const QList<FragmentInfo> &fragments,
                    const QList<FragmentProps> &props, const EvalContext &ctx)
{
    CaretState caret;
    const TextCaret &c = set.caret;
    if (!c.enabled)
        return caret;

    const TimeUs elapsed = std::max<TimeUs>(0, ctx.timelineUs - ctx.windowStartUs);
    const TimeUs end = ctx.windowStartUs + ctx.windowDurationUs;

    bool show = false;
    if (in.active) {
        const TimeUs revealEnd = set.in.delayUs + in.durationUs;
        show = c.holdAfterUs < 0 || elapsed <= revealEnd + c.holdAfterUs;
    }
    if (out.active && hasStepStagger(resolved.out)) {
        const TimeUs outStart = end - set.out.delayUs - out.durationUs;
        show = show || ctx.timelineUs >= outStart;
    }
    if (!in.active && !out.active)
        show = true;
    if (!show)
        return caret;

    const TimeUs period = c.blinkOnUs + c.blinkOffUs;
    caret.visible = period <= 0 || (elapsed % period) < c.blinkOnUs;

    caret.afterFragment = -1;
    for (int i = 0; i < props.size(); ++i)
        if (props[i].opacity > 0.5)
            caret.afterFragment = i;
    caret.line = caret.afterFragment >= 0 ? fragments[caret.afterFragment].lineIndex : 0;
    caret.widthPx = c.widthEm * ctx.emPx;
    caret.heightPx = c.heightEm * ctx.emPx;
    caret.color = c.color.isValid() ? c.color : ctx.baseFillColor;
    return caret;
}

} // namespace

double rangeSelectorCoverage(const TextRangeSelector &sel, int domainIndex, int domainSize,
                             double progress)
{
    if (domainSize <= 0)
        return 0.0;
    const double s = sel.start.at(progress);
    const double e = sel.end.at(progress);
    const double o = sel.offset.at(progress);
    double r0, r1;
    if (sel.units == TextSelectorUnits::Percent) {
        r0 = domainSize * (s + o) / 100.0;
        r1 = domainSize * (e + o) / 100.0;
    } else {
        r0 = s + o;
        r1 = e + o;
    }
    if (r0 > r1)
        std::swap(r0, r1);
    double len = std::max(r1 - r0, std::numeric_limits<double>::epsilon());

    const double amount = pin(sel.amount.at(progress) / 100.0, -1.0, 1.0);
    const double easeLo = pin(sel.easeLo.at(progress) / 100.0, -1.0, 1.0);
    const double easeHi = pin(sel.easeHi.at(progress) / 100.0, -1.0, 1.0);

    const ShapeInfo &info = shapeInfo(sel.shape);
    double crs = info.crs;
    if (sel.shape == TextSelectorShape::Square) {
        // AE squares have a "smoothness" that widens the edges into a ramp: move the range
        // outward by half of it and grow the cubic ramp to match.
        const double sm = pin(sel.smoothness.at(progress) / 100.0, 0.0, 1.0);
        r0 -= sm / 2.0;
        len += sm;
        crs += sm / len;
    }

    // Mid-unit sampling, like Skottie: the unit sits at index + 0.5.
    const double t = (domainIndex + 0.5 - r0) / len;
    double u = std::min(t - info.e0, info.e1 - t);
    if (crs > 0.0)
        u /= crs;
    else
        u = u > 0.0 ? 1.0 : (u < 0.0 ? 0.0 : 1.0);
    const double y = unitCubic(info.ctrl0, info.ctrl1, clamp01(u));
    const double coverage = unitCubic(easeVec(easeLo), QPointF(1.0, 1.0) - easeVec(easeHi), y);
    return amount * coverage;
}

double reindexForOrder(int index, int count, TextAnimOrder order, quint32 seed)
{
    if (count <= 1)
        return 0.0;
    switch (order) {
    case TextAnimOrder::Forward:
        return index;
    case TextAnimOrder::Backward:
        return count - 1 - index;
    case TextAnimOrder::CenterOut:
        return std::abs(index - (count - 1) / 2.0);
    case TextAnimOrder::Random: {
        // Stable per-index pseudo-random slot so the shuffle holds still across frames. Seed 0
        // is the legacy table; other seeds give a different, equally stable shuffle.
        const quint32 h = static_cast<quint32>(qHash(static_cast<quint32>(index) * 2654435761u ^ seed)) ^ 0x9e3779b9u;
        return (h & 0xffffu) / 65535.0 * (count - 1);
    }
    }
    return index;
}

double maxReindex(int count, TextAnimOrder order)
{
    if (count <= 1)
        return 0.0;
    if (order == TextAnimOrder::CenterOut)
        return (count - 1) / 2.0;
    return count - 1;
}

double staggerCoverage(const TextRangeSelector &sel, double slot, TimeUs elapsedUs)
{
    const double settledNum = static_cast<double>(elapsedUs) - slot * static_cast<double>(sel.staggerUs);
    if (sel.durationUs <= 0)
        return settledNum >= 0.0 ? 0.0 : 1.0;
    const double settled = settledNum / static_cast<double>(sel.durationUs);
    return 1.0 - sel.ease.value(settled);
}

char32_t scrambleGlyph(const TextAnimScramble &scramble, int seed, TimeUs timelineUs)
{
    static const QString kDefault = QStringLiteral("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789#$%&@");
    const QList<uint> set = (scramble.charset.isEmpty() ? kDefault : scramble.charset).toUcs4();
    const double rate = std::max(0.1, scramble.rateHz);
    const qint64 tick = static_cast<qint64>(std::floor(static_cast<double>(timelineUs) / 1e6 * rate));
    const double h = hash01(static_cast<quint32>(seed) + 1u, static_cast<quint32>(tick));
    return static_cast<char32_t>(set.at(std::min<qsizetype>(set.size() - 1, static_cast<qsizetype>(h * static_cast<double>(set.size())))));
}

double karaokeCoverage(const TextRangeSelector &sel, int wordIndex, const EvalContext &ctx)
{
    const int active = ctx.activeWordIndex;
    const bool enveloped = sel.attackUs > 0 || sel.releaseUs > 0 || sel.accumulate;
    if (!enveloped || ctx.activeWordStartUs < 0) {
        if (sel.accumulate)
            return active >= 0 && wordIndex <= active ? 1.0 : 0.0;
        return wordIndex == active ? 1.0 : 0.0;
    }
    const TimeUs t = ctx.timelineUs;
    const auto attack = [&](TimeUs sinceUs) {
        return sel.attackUs > 0
                   ? sel.ease.value(clamp01(static_cast<double>(std::max<TimeUs>(0, sinceUs)) / static_cast<double>(sel.attackUs)))
                   : 1.0;
    };
    if (sel.accumulate) {
        if (active < 0 || wordIndex < 0 || wordIndex > active)
            return 0.0;
        if (wordIndex >= ctx.words.startUs.size())
            return 1.0;
        return attack(t - ctx.words.startUs.at(wordIndex));
    }
    if (wordIndex == active) {
        const TimeUs u = std::max<TimeUs>(0, t - ctx.activeWordStartUs);
        if (!sel.pulse || u < sel.attackUs || sel.releaseUs <= 0)
            return attack(u);
        const double r = static_cast<double>(u - sel.attackUs) / static_cast<double>(sel.releaseUs);
        return r >= 1.0 ? 0.0 : sel.ease.value(1.0 - r);
    }
    if (!sel.pulse && sel.releaseUs > 0 && wordIndex == ctx.previousWordIndex && ctx.wordSwitchUs >= 0) {
        const double r = static_cast<double>(std::max<TimeUs>(0, t - ctx.wordSwitchUs)) / static_cast<double>(sel.releaseUs);
        return r >= 1.0 ? 0.0 : sel.ease.value(1.0 - r);
    }
    return 0.0;
}

void resolveActiveWord(EvalContext &ctx)
{
    ctx.activeWordStartUs = ctx.activeWordEndUs = ctx.wordSwitchUs = -1;
    ctx.previousWordIndex = -1;
    const int w = ctx.activeWordIndex;
    if (w < 0 || w >= ctx.words.startUs.size())
        return;
    ctx.activeWordStartUs = ctx.words.startUs.at(w);
    ctx.activeWordEndUs = w < ctx.words.endUs.size() ? ctx.words.endUs.at(w) : ctx.activeWordStartUs;
    if (w > 0) {
        ctx.previousWordIndex = w - 1;
        ctx.wordSwitchUs = ctx.activeWordStartUs;
    }
}

Frame evaluateTextAnimation(const TextAnimationSet &set, const ResolvedSlots &resolved,
                            const QList<FragmentInfo> &fragments, const Domains &domains,
                            const EvalContext &ctx)
{
    Frame frame;
    const qsizetype n = fragments.size();
    frame.props.resize(n);

    const SlotTime inTime = slotTimeFor(TextAnimSlotKind::In, set.in, resolved.in, domains, ctx);
    const SlotTime outTime = slotTimeFor(TextAnimSlotKind::Out, set.out, resolved.out, domains, ctx);
    const SlotTime loopTime = slotTimeFor(TextAnimSlotKind::Loop, set.loop, resolved.loop, domains, ctx);

    bool timeDriven = false;
    QList<double> coverage(n);
    const auto runSlot = [&](const QList<TextAnimator> &animators, const SlotTime &st) {
        if (!st.active)
            return;
        for (const TextAnimator &animator : animators) {
            if (!animator.enabled)
                continue;
            if (st.timeDriven)
                timeDriven = true;
            for (const TextRangeSelector &sel : animator.selectors)
                if (sel.driver == TextSelectorDriver::Wiggle)
                    timeDriven = true;
            frame.collapseHidden = frame.collapseHidden || animator.collapseHidden;

            const bool block = isBlockAnimator(animator);
            const double initial = animator.selectors.isEmpty() ? 1.0 : 0.0;
            if (block) {
                // One coverage for the whole block; the geometry-independent selectors only need
                // a representative fragment.
                double a = initial;
                const FragmentInfo probe = n > 0 ? fragments[0] : FragmentInfo{};
                for (const TextRangeSelector &sel : animator.selectors)
                    a = combineCoverage(sel.mode, a, selectorCoverage(sel, probe, domains, st, ctx));
                applyBlockProps(animator.props, a, st.progress, frame.block, ctx);
                if (animator.props.echo.enabled && a > 0.0)
                    timeDriven = true;
                if (animator.props.particles.enabled) {
                    // Grains are in flight while the slot runs (a loop never settles), so the pose
                    // is not a held one; outside that the layer reads as plain text again.
                    const TextParticleMode mode = animator.props.particles.mode;
                    const bool running = mode == TextParticleMode::Sparkle
                                         || (mode == TextParticleMode::Dust ? st.progress < 1.0 : st.progress > 0.0);
                    if (running) {
                        timeDriven = true;
                        frame.block.particles = animator.props.particles;
                        const double slotSec = mode == TextParticleMode::Sparkle ? 0.0 : usToSeconds(st.durationUs);
                        frame.block.particleSlotSec = slotSec;
                        frame.block.particleClockSec = mode == TextParticleMode::Sparkle ? st.elapsedSec : st.progress * slotSec;
                    }
                }
                for (FragmentProps &p : frame.props)
                    applyFragmentProps(animator.props, a, st.progress, p, ctx, false, 0);
                continue;
            }
            for (int i = 0; i < n; ++i) {
                double a = initial;
                for (const TextRangeSelector &sel : animator.selectors)
                    a = combineCoverage(sel.mode, a, selectorCoverage(sel, fragments[i], domains, st, ctx));
                coverage[i] = a;
            }
            for (int i = 0; i < n; ++i)
                applyFragmentProps(animator.props, coverage[i], st.progress, frame.props[i], ctx, true,
                                   fragments[i].charIndex);
        }
    };
    runSlot(resolved.in, inTime);
    runSlot(resolved.out, outTime);
    runSlot(resolved.loop, loopTime);

    for (FragmentProps &p : frame.props) {
        p.opacity = clamp01(p.opacity);
        p.hidden = p.opacity <= 0.001;
    }
    frame.block.opacity = clamp01(frame.block.opacity);

    applyLineAdjustments(fragments, frame.collapseHidden, ctx.alignFactor, frame.props);

    frame.caret = caretFor(set, resolved, inTime, outTime, fragments, frame.props, ctx);

    bool identity = isIdentity(frame.block);
    for (const FragmentProps &p : frame.props)
        identity = identity && isIdentity(p);
    frame.isStatic = identity && !timeDriven && !set.caret.enabled;
    frame.poseHash = frame.isStatic ? 0 : poseHashOf(frame);
    return frame;
}

void applyWordAnimation(Frame &frame, const TextAnimationSet &set, const ResolvedSlots &resolved,
                        const QList<FragmentInfo> &fragments, int wordIndex, TimeUs wordStartUs,
                        TimeUs wordEndUs, const EvalContext &ctx)
{
    if (ctx.timelineUs < wordStartUs || frame.props.size() != fragments.size())
        return;
    QList<int> idx;
    for (int i = 0; i < fragments.size(); ++i)
        if (fragments[i].wordIndex == wordIndex)
            idx.append(i);
    if (idx.isEmpty())
        return;

    ResolvedSlots local;
    local.in = resolved.in;
    if (ctx.timelineUs < wordEndUs)
        local.loop = resolved.loop;
    if (local.in.isEmpty() && local.loop.isEmpty())
        return;
    // A whole-block animator acts on the word it was fired for.
    for (QList<TextAnimator> *list : {&local.in, &local.loop}) {
        for (TextAnimator &a : *list) {
            if (a.selectors.isEmpty()) {
                TextRangeSelector everything;
                everything.driver = TextSelectorDriver::Curves;
                everything.domain = TextSelectorDomain::Words;
                a.selectors.append(everything);
            }
            for (TextRangeSelector &sel : a.selectors)
                if (sel.domain == TextSelectorDomain::All)
                    sel.domain = TextSelectorDomain::Words;
        }
    }
    TextAnimationSet localSet = set;
    localSet.out = TextAnimationSlot{};
    localSet.caret = TextCaret{};

    const FragmentInfo &first = fragments[idx.first()];
    const FragmentInfo &last = fragments[idx.last()];
    QList<FragmentInfo> sub;
    for (int k = 0; k < idx.size(); ++k) {
        FragmentInfo f = fragments[idx[k]];
        f.charIndex -= first.charIndex;
        f.nonSpaceIndex = k;
        f.wordIndex = 0;
        f.lineIndex -= first.lineIndex;
        sub.append(f);
    }
    Domains d;
    d.chars = last.charIndex - first.charIndex + 1;
    d.nonSpaceChars = static_cast<int>(idx.size());
    d.words = 1;
    d.lines = last.lineIndex - first.lineIndex + 1;

    EvalContext subCtx = ctx;
    subCtx.windowStartUs = wordStartUs;
    subCtx.windowDurationUs = std::max<TimeUs>(1, wordEndUs - wordStartUs);
    subCtx.activeWordIndex = ctx.activeWordIndex == wordIndex ? 0 : -1;
    subCtx.words = {};
    resolveActiveWord(subCtx);

    const Frame result = evaluateTextAnimation(localSet, local, sub, d, subCtx);
    if (result.isStatic)
        return;
    for (int k = 0; k < idx.size(); ++k) {
        FragmentProps &m = frame.props[idx[k]];
        const FragmentProps &s = result.props[k];
        m.dx += s.dx;
        m.dy += s.dy;
        m.scaleX *= s.scaleX;
        m.scaleY *= s.scaleY;
        m.rotation += s.rotation;
        m.skew += s.skew;
        m.opacity = clamp01(m.opacity * s.opacity);
        m.fillOpacity *= s.fillOpacity;
        m.strokeOpacity *= s.strokeOpacity;
        m.glow *= s.glow;
        m.blurPx += s.blurPx;
        m.strokeWidthDelta += s.strokeWidthDelta;
        if (s.fillColor)
            m.fillColor = s.fillColor;
        if (s.strokeColor)
            m.strokeColor = s.strokeColor;
        if (s.wipeProgress >= 0.0) {
            m.wipeProgress = m.wipeProgress < 0.0 ? s.wipeProgress : std::min(m.wipeProgress, s.wipeProgress);
            m.wipeAngle = s.wipeAngle;
            m.wipeSoftness = s.wipeSoftness;
        }
        m.hidden = m.opacity <= 0.001;
        m.wordAnchor = true;
    }
    frame.isStatic = false;
    frame.poseHash = poseHashOf(frame);
}

Bounds animationBounds(const ResolvedSlots &resolved, const EvalContext &ctx)
{
    Bounds b;
    // Back / Bounce easings overshoot the resting pose a little; reserve for it.
    constexpr double kOvershoot = 1.15;
    const auto visit = [&](const QList<TextAnimator> &animators) {
        for (const TextAnimator &a : animators) {
            if (!a.enabled)
                continue;
            const TextAnimatorProps &p = a.props;
            b.maxDx += std::abs(resolveLength(p.position.x.maxAbs(), p.position.unit, true, p.position.maxPx, ctx)) * kOvershoot;
            b.maxDy += std::abs(resolveLength(p.position.y.maxAbs(), p.position.unit, false, p.position.maxPx, ctx)) * kOvershoot;
            b.maxBlurPx += p.blur.maxAbs() * ctx.renderScale;
            const double scale = std::max(p.scaleX.maxAbs(), p.scaleY.maxAbs()) / 100.0;
            if (scale > 1.0)
                b.maxScale *= scale * kOvershoot;
            b.maxRotationDeg += p.rotation.maxAbs();
            b.maxTrackingPx += std::abs(resolveLength(p.tracking.maxAbs(), p.trackingUnit, true, 0.0, ctx));
            if (p.slice.enabled)
                b.maxExtraPx += p.slice.offsetPx * ctx.renderScale;
            if (p.particles.enabled)
                b.maxExtraPx += p.particles.reachPx() * ctx.renderScale;
            if (p.echo.enabled) {
                b.maxGrow += p.echo.count * p.echo.scaleStep / 100.0;
                b.maxExtraPx += (p.echo.count * (std::abs(p.echo.offsetX) + std::abs(p.echo.offsetY)) + p.echo.width)
                                * ctx.renderScale;
            }
        }
    };
    visit(resolved.in);
    visit(resolved.out);
    visit(resolved.loop);
    return b;
}

} // namespace textanim
} // namespace drift

// ---------------------------------------------------------------------------------------------
// JSON and enum spellings

namespace drift {

namespace {

using json::Generic;
using json::text::Object;

// A parameter is a number or {value, curve}; only the curve has anything to migrate (E1).
void migrateParamJson(Generic *param)
{
    Object *object = param ? param->get_if<Object>() : nullptr;
    if (!object)
        return;
    if (Generic *curve = json::text::member(*object, "curve"))
        migrateKeyframesJson(*curve);
}

void migrateSelectorJson(Generic &selector)
{
    auto *object = selector.get_if<Object>();
    if (!object)
        return;
    // T10: the gallery's unit names are the current ones; the older domain spellings map onto them.
    if (json::text::member(*object, "domain")) {
        json::text::renameValue(*object, "domain", "all", "block");
        json::text::renameValue(*object, "domain", "chars", "character");
        json::text::renameValue(*object, "domain", "characters", "character");
        json::text::renameValue(*object, "domain", "characterNoSpaces", "character");
        json::text::renameValue(*object, "domain", "words", "word");
        json::text::renameValue(*object, "domain", "lines", "line");
    } else {
        // T11
        (*object)["domain"] = json::text::string("word");
    }
    json::text::numberToBool(*object, "pulse");
    json::text::numberToBool(*object, "accumulate");
    if (Generic *ease = json::text::member(*object, "ease"))
        migrateTextEaseJson(*ease);
    for (const char *key : {"start", "end", "offset", "amount", "easeLo", "easeHi", "smoothness"})
        migrateParamJson(json::text::member(*object, key));
}

} // namespace

void migrateTextEaseJson(json::Generic &ease)
{
    if (!ease.is_string())
        return;
    const QString text = QString::fromStdString(ease.get_string());
    if (!text.startsWith(QLatin1String("cubic-bezier(")))
        return;
    // T14: an out-of-range CSS string was always the default ease.
    const std::optional<EasingSpec> css = EasingSpec::parseCss(text);
    if (css && css->kind == EasingSpec::Kind::Bezier)
        ease = json::toGeneric(json::wire::BezierEase{QPointF(css->x1, css->y1), QPointF(css->x2, css->y2), "bezier"});
    else
        ease.data = std::string("easeOut");
}

void migrateTextAnimatorJson(json::Generic &animator)
{
    auto *object = animator.get_if<Object>();
    if (!object)
        return;
    json::text::numberToBool(*object, "enabled");
    json::text::numberToBool(*object, "collapseHidden");
    if (auto *selectors = json::text::member(*object, "selectors"); selectors && selectors->is_array()) {
        for (Generic &selector : selectors->get_array())
            migrateSelectorJson(selector);
    }
    Object *props = json::text::objectAt(*object, "props");
    if (!props)
        return;
    // T12: `scale` is the shorthand for a uniform scale, and wins over scaleX / scaleY.
    if (Generic *scale = json::text::member(*props, "scale")) {
        const Generic uniform = *scale;
        (*props)["scaleX"] = uniform;
        (*props)["scaleY"] = uniform;
        props->erase(std::string_view("scale"));
    }
    for (const char *key : {"scaleX", "scaleY", "rotation", "skew", "opacity", "fillOpacity", "strokeOpacity", "glow",
                            "blur", "tracking", "lineSpacing", "strokeWidth"})
        migrateParamJson(json::text::member(*props, key));
    if (Object *position = json::text::objectAt(*props, "position")) {
        migrateParamJson(json::text::member(*position, "x"));
        migrateParamJson(json::text::member(*position, "y"));
    }
    for (const char *key : {"wipe", "slice", "scramble", "echo", "particles"})
        json::text::enableByDefault(*props, key);
    if (Object *echo = json::text::objectAt(*props, "echo"))
        json::text::numberToBool(*echo, "rainbow");
    if (Object *particles = json::text::objectAt(*props, "particles")) {
        json::text::numberToBool(*particles, "additive");
        json::text::numberToBool(*particles, "textColor");
    }
}

void migrateTextCaretJson(json::Generic &caret)
{
    if (auto *object = caret.get_if<Object>())
        json::text::numberToBool(*object, "enabled");
}

void migrateTextAnimationSlotJson(json::Generic &slot)
{
    auto *object = slot.get_if<Object>();
    if (!object)
        return;
    json::text::numberToBool(*object, "enabled");
    if (auto *animators = json::text::member(*object, "animators"); animators && animators->is_array()) {
        for (Generic &animator : animators->get_array())
            migrateTextAnimatorJson(animator);
    }
}

void migrateTextAnimationSetJson(json::Generic &set)
{
    auto *object = set.get_if<Object>();
    if (!object)
        return;
    for (const char *key : {"in", "out", "loop"}) {
        if (Generic *slot = json::text::member(*object, key))
            migrateTextAnimationSlotJson(*slot);
    }
    if (Generic *caret = json::text::member(*object, "caret"))
        migrateTextCaretJson(*caret);
}

QString textSelectorDriverToString(TextSelectorDriver d) { return json::enumName(d); }
TextSelectorDriver textSelectorDriverFromString(const QString &s) { return json::enumFromName<TextSelectorDriver>(s).value_or(TextSelectorDriver::Stagger); }
QString textSelectorDomainToString(TextSelectorDomain d) { return json::enumName(d); }
TextSelectorDomain textSelectorDomainFromString(const QString &s)
{
    if (s == QLatin1String("all"))
        return TextSelectorDomain::All;
    if (s == QLatin1String("chars") || s == QLatin1String("characters") || s == QLatin1String("characterNoSpaces"))
        return TextSelectorDomain::CharsExcludingSpaces;
    if (s == QLatin1String("words"))
        return TextSelectorDomain::Words;
    if (s == QLatin1String("lines"))
        return TextSelectorDomain::Lines;
    return json::enumFromName<TextSelectorDomain>(s).value_or(TextSelectorDomain::Words);
}
QString textSelectorUnitsToString(TextSelectorUnits u) { return json::enumName(u); }
TextSelectorUnits textSelectorUnitsFromString(const QString &s) { return json::enumFromName<TextSelectorUnits>(s).value_or(TextSelectorUnits::Percent); }
QString textSelectorShapeToString(TextSelectorShape v) { return json::enumName(v); }
TextSelectorShape textSelectorShapeFromString(const QString &s) { return json::enumFromName<TextSelectorShape>(s).value_or(TextSelectorShape::Square); }
QString textSelectorModeToString(TextSelectorMode v) { return json::enumName(v); }
TextSelectorMode textSelectorModeFromString(const QString &s) { return json::enumFromName<TextSelectorMode>(s).value_or(TextSelectorMode::Add); }
QString textWiggleWaveToString(TextWiggleWave v) { return json::enumName(v); }
TextWiggleWave textWiggleWaveFromString(const QString &s) { return json::enumFromName<TextWiggleWave>(s).value_or(TextWiggleWave::Sine); }
QString textLengthUnitToString(TextLengthUnit v) { return json::enumName(v); }
TextLengthUnit textLengthUnitFromString(const QString &s) { return json::enumFromName<TextLengthUnit>(s).value_or(TextLengthUnit::Px); }
QString textAnchorGroupingToString(TextAnchorGrouping v) { return json::enumName(v); }
TextAnchorGrouping textAnchorGroupingFromString(const QString &s) { return json::enumFromName<TextAnchorGrouping>(s).value_or(TextAnchorGrouping::Character); }
QString textAnimSlotKindToString(TextAnimSlotKind v) { return json::enumName(v); }
TextAnimSlotKind textAnimSlotKindFromString(const QString &s) { return json::enumFromName<TextAnimSlotKind>(s).value_or(TextAnimSlotKind::In); }
QString textCaretShapeToString(TextCaret::Shape v) { return json::enumName(v); }
TextCaret::Shape textCaretShapeFromString(const QString &s) { return json::enumFromName<TextCaret::Shape>(s).value_or(TextCaret::Shape::Bar); }

QJsonValue textAnimParamToJson(const TextAnimParam &p)
{
    return json::toQJsonValue(json::write(p));
}

Expected<TextAnimParam> textAnimParamFromJson(const QJsonValue &v, double fallback)
{
    if (v.isDouble() || v.isNull() || v.isUndefined()) {
        TextAnimParam p(fallback);
        if (v.isDouble())
            p.value = v.toDouble();
        return p;
    }
    if (!v.isObject())
        return std::unexpected(QStringLiteral("text animation parameter must be a number or an object"));
    Generic doc = json::toGenericValue(v);
    if (auto *object = doc.get_if<Object>()) {
        if (!json::text::member(*object, "value"))
            (*object)["value"] = json::text::number(fallback);
        migrateParamJson(&doc);
    }
    return json::readTextGeneric<TextAnimParam>(doc, "text animation parameter");
}

QJsonValue textEaseSpecToJson(const TextEaseSpec &e)
{
    return json::toQJsonValue(json::write(e));
}

Expected<TextEaseSpec> textEaseSpecFromJson(const QJsonValue &v)
{
    if (v.isNull() || v.isUndefined())
        return TextEaseSpec{};
    if (!v.isString() && !v.isObject())
        return std::unexpected(QStringLiteral("text ease must be a string or an object"));
    Generic doc = json::toGenericValue(v);
    migrateTextEaseJson(doc);
    return json::readTextGeneric<TextEaseSpec>(doc, "text ease");
}

QJsonObject textRangeSelectorToJson(const TextRangeSelector &s)
{
    return json::writeTextObject(s);
}

Expected<TextRangeSelector> textRangeSelectorFromJson(const QJsonObject &o)
{
    if (o.isEmpty())
        return TextRangeSelector{};
    Generic doc = json::toGeneric(o);
    migrateSelectorJson(doc);
    return json::readTextGeneric<TextRangeSelector>(doc, "text selector");
}

double TextAnimParticles::reachPx() const
{
    const double travel = speed * (1.0 + speedVar) * life * (1.0 + lifeVar);
    const double fall = 0.5 * (std::abs(gravity) + std::abs(wind)) * life * life * (1.0 + lifeVar) * (1.0 + lifeVar);
    return std::min(600.0, travel + fall + size * 2.0 + 4.0);
}

QJsonObject textAnimatorToJson(const TextAnimator &a)
{
    return json::writeTextObject(a);
}

Expected<TextAnimator> textAnimatorFromJson(const QJsonObject &o)
{
    if (o.isEmpty())
        return TextAnimator{};
    Generic doc = json::toGeneric(o);
    migrateTextAnimatorJson(doc);
    return json::readTextGeneric<TextAnimator>(doc, "text animator");
}

QJsonObject textCaretToJson(const TextCaret &c)
{
    return json::writeTextObject(c);
}

Expected<TextCaret> textCaretFromJson(const QJsonObject &o)
{
    if (o.isEmpty())
        return TextCaret{};
    Generic doc = json::toGeneric(o);
    migrateTextCaretJson(doc);
    return json::readTextGeneric<TextCaret>(doc, "text caret");
}

QJsonObject textAnimationSlotToJson(const TextAnimationSlot &s)
{
    return json::writeTextObject(s);
}

Expected<TextAnimationSlot> textAnimationSlotFromJson(const QJsonObject &o)
{
    if (o.isEmpty())
        return TextAnimationSlot{};
    Generic doc = json::toGeneric(o);
    migrateTextAnimationSlotJson(doc);
    return json::readTextGeneric<TextAnimationSlot>(doc, "text animation slot");
}

QJsonObject textAnimationSetToJson(const TextAnimationSet &set)
{
    return json::writeTextObject(set);
}

Expected<TextAnimationSet> textAnimationSetFromJson(const QJsonObject &o)
{
    if (o.isEmpty())
        return TextAnimationSet{};
    Generic doc = json::toGeneric(o);
    migrateTextAnimationSetJson(doc);
    return json::readTextGeneric<TextAnimationSet>(doc, "text animation");
}

quint64 textAnimationSetHash(const TextAnimationSet &set)
{
    // The JSON is the canonical spelling of everything that matters; hashing it is far simpler
    // than a field-by-field hash that every new member would have to remember to join.
    return qHash(QJsonDocument(textAnimationSetToJson(set)).toJson(QJsonDocument::Compact));
}

bool isShaderTextAnimationId(const QString &presetId)
{
    return presetId.startsWith(kShaderTextAnimationPrefix);
}

QString shaderTextAnimationPackageId(const QString &presetId)
{
    return isShaderTextAnimationId(presetId) ? presetId.mid(kShaderTextAnimationPrefix.size()) : QString();
}

std::optional<double> shaderTextSlotProgress(TextAnimSlotKind kind, const TextAnimationSlot &slot,
                                             TimeUs defaultDurationUs, TimeUs windowStartUs,
                                             TimeUs windowDurationUs, TimeUs timelineUs)
{
    if (!slot.enabled || windowDurationUs <= 0)
        return std::nullopt;
    const TimeUs windowEnd = windowStartUs + windowDurationUs;
    if (kind == TextAnimSlotKind::Loop) {
        const TimeUs elapsed = std::max<TimeUs>(0, timelineUs - windowStartUs);
        TimeUs period = slot.periodUs;
        if (period <= 0)
            period = secondsToUs(scalarParam(slot.params, QStringLiteral("period"), usToSeconds(defaultDurationUs)));
        if (period > 0)
            return static_cast<double>(elapsed % period) / static_cast<double>(period);
        return clamp01(static_cast<double>(elapsed) / static_cast<double>(windowDurationUs));
    }

    TimeUs duration = slot.durationUs;
    if (duration <= 0)
        duration = secondsToUs(scalarParam(slot.params, QStringLiteral("duration"), usToSeconds(defaultDurationUs)));
    duration = std::min(duration, windowDurationUs);
    if (duration <= 0)
        return std::nullopt;

    double linear;
    if (kind == TextAnimSlotKind::In) {
        const TimeUs elapsed = timelineUs - windowStartUs - slot.delayUs;
        if (elapsed >= duration)
            return std::nullopt;
        linear = clamp01(static_cast<double>(elapsed) / static_cast<double>(duration));
    } else {
        const TimeUs remaining = windowEnd - slot.delayUs - timelineUs;
        if (remaining >= duration)
            return std::nullopt;
        linear = 1.0 - clamp01(static_cast<double>(remaining) / static_cast<double>(duration));
    }
    TextEaseSpec ease;
    const auto it = slot.params.constFind(QStringLiteral("ease"));
    ease.kind = textEaseKindFromString(it != slot.params.constEnd() ? it->text : QStringLiteral("smooth"));
    const double eased = ease.value(linear);
    return eased;
}

} // namespace drift
