#pragma once

#include "core/text/animation/TextAnimator.h"
#include "core/text/TextStyle.h"

#include <QHash>
#include <QList>
#include <QPointF>
#include <QRectF>
#include <QtMath>

#include <cmath>

#include "include/core/SkMatrix.h"

// The 2D motion of each text piece: the bend, the animator's move / rotate / skew / scale about the
// anchor, the karaoke word's scale and the emoji pop. The 2D painter draws with these and the 3D
// text path moves its extruded pieces with the same matrices, so the two always agree.

namespace drift::skia {

// The arc a bent single line sits on: chord = the line's extent, rise = textBendRise. Glyphs keep
// their advances along the arc and the slack the longer arc leaves is split between the ends.
struct Bend
{
    bool active = false;
    double left = 0, width = 0, baseline = 0;
    double radius = 0, sweep = 0, arcLen = 0;
    bool up = true;
    QPointF centre;

    SkMatrix matrixFor(double x0, double baselineY) const
    {
        const double d = (x0 - left) + (arcLen - width) / 2.0;
        const double phi = -sweep / 2.0 + d / radius;
        QPointF pos;
        double rot;
        if (up) {
            pos = centre + QPointF(radius * std::sin(phi), -radius * std::cos(phi));
            rot = phi;
        } else {
            pos = centre + QPointF(radius * std::sin(phi), radius * std::cos(phi));
            rot = -phi;
        }
        SkMatrix m = SkMatrix::Translate(float(pos.x()), float(pos.y()));
        m.preConcat(SkMatrix::RotateRad(float(rot)));
        m.preConcat(SkMatrix::Translate(float(-x0), float(-baselineY)));
        return m;
    }
};

// What a piece's matrix depends on in the layout, block-local.
struct PieceBox
{
    QRectF cellRect;
    double baselineY = 0.0;
    int line = 0;
    int wordIndex = 0;
    int role = 0;       // the layout's role, before the karaoke word takes Active
    bool emoji = false; // a colour glyph run
};

struct PieceMotion
{
    const QList<textanim::FragmentProps> *props = nullptr; // index-parallel with the pieces; missing = identity
    TextAnchorGrouping grouping = TextAnchorGrouping::Character;
    QPointF alignment;
    QRectF ink;                // the whole block's ink, the anchor box of the All grouping
    const Bend *bend = nullptr; // null or inactive = straight
    int activeWord = -1;       // the word a Karaoke accent gives the Active role; -1 for none
    double activeScale = 1.0;  // the Active role's size factor
    const QHash<int, double> *emojiScale = nullptr; // word index -> pop scale
};

// `box(i)` returns the PieceBox of piece i. `out` is caller-owned and holds `count` matrices; nothing
// allocates, so it can run every frame.
template <class BoxAt>
void computePieceMatrices(int count, const BoxAt &box, const PieceMotion &motion, SkMatrix *out)
{
    static const textanim::FragmentProps kIdentity;
    const auto propsAt = [&](int i) -> const textanim::FragmentProps & {
        return motion.props && i < motion.props->size() ? motion.props->at(i) : kIdentity;
    };

    QRectF activeBox;
    if (motion.activeWord >= 0) {
        for (int i = 0; i < count; ++i) {
            const PieceBox b = box(i);
            if (b.wordIndex == motion.activeWord)
                activeBox = activeBox.isNull() ? b.cellRect : activeBox.united(b.cellRect);
        }
    }

    for (int i = 0; i < count; ++i) {
        const PieceBox piece = box(i);
        const textanim::FragmentProps &p = propsAt(i);

        QRectF anchorBox = piece.cellRect;
        const TextAnchorGrouping grouping =
            motion.grouping == TextAnchorGrouping::Character && p.wordAnchor ? TextAnchorGrouping::Word : motion.grouping;
        switch (grouping) {
        case TextAnchorGrouping::Character:
            break;
        case TextAnchorGrouping::Word:
            for (int j = 0; j < count; ++j) {
                const PieceBox other = box(j);
                if (other.wordIndex == piece.wordIndex && other.line == piece.line)
                    anchorBox = anchorBox.united(other.cellRect);
            }
            break;
        case TextAnchorGrouping::Line:
            for (int j = 0; j < count; ++j) {
                const PieceBox other = box(j);
                if (other.line == piece.line)
                    anchorBox = anchorBox.united(other.cellRect);
            }
            break;
        case TextAnchorGrouping::All:
            anchorBox = motion.ink;
            break;
        }
        const QPointF anchor(anchorBox.center().x() + anchorBox.width() * 0.5 * motion.alignment.x(),
                             piece.baselineY + anchorBox.height() * 0.5 * motion.alignment.y());

        SkMatrix m = motion.bend && motion.bend->active ? motion.bend->matrixFor(piece.cellRect.left(), piece.baselineY)
                                                        : SkMatrix::I();
        SkMatrix anim = SkMatrix::Translate(float(anchor.x() + p.dx), float(anchor.y() + p.dy));
        anim.preConcat(SkMatrix::RotateDeg(float(p.rotation)));
        anim.preConcat(SkMatrix::Skew(float(std::tan(qDegreesToRadians(p.skew))), 0.0f));
        anim.preConcat(SkMatrix::Scale(float(p.scaleX), float(p.scaleY)));
        anim.preConcat(SkMatrix::Translate(float(-anchor.x()), float(-anchor.y())));
        m.preConcat(anim);

        if (motion.activeWord >= 0 && piece.wordIndex == motion.activeWord && (piece.role == kRoleBase || piece.role == kRoleActive) && motion.activeScale > 0.0
            && !qFuzzyCompare(motion.activeScale, 1.0)) {
            const QPointF c = activeBox.center();
            m.preConcat(SkMatrix::Translate(float(c.x()), float(c.y())));
            m.preConcat(SkMatrix::Scale(float(motion.activeScale), float(motion.activeScale)));
            m.preConcat(SkMatrix::Translate(float(-c.x()), float(-c.y())));
        }
        if (piece.emoji && motion.emojiScale) {
            const auto pop = motion.emojiScale->constFind(piece.wordIndex);
            if (pop != motion.emojiScale->constEnd() && *pop > 0.001) {
                const QPointF c = piece.cellRect.center();
                m.preConcat(SkMatrix::Translate(float(c.x()), float(c.y())));
                m.preConcat(SkMatrix::Scale(float(*pop), float(*pop)));
                m.preConcat(SkMatrix::Translate(float(-c.x()), float(-c.y())));
            }
        }
        out[i] = m;
    }
}

} // namespace drift::skia
