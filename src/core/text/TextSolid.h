#pragma once

#include "core/base/Expected.h"

#include <QColor>
#include <QJsonObject>
#include <QString>

// Real 3D text: the glyph outlines extruded into a solid with a bevelled edge, drawn by the model
// renderer instead of painted flat. Lengths are in em (multiples of the style's pixel size), so the
// solid scales with the text.

namespace drift {

enum class TextBevelProfile { Chamfer, Round };

QString textBevelProfileToString(TextBevelProfile profile);
TextBevelProfile textBevelProfileFromString(const QString &profile);

struct TextSolid
{
    bool enabled = false;
    double depth = 0.25;     // em, front face to back
    double bevelSize = 0.03; // em; clamped to half the depth when the mesh is built
    int bevelSegments = 2;   // 0..8, Round only; 0 reads as a Chamfer
    TextBevelProfile bevelProfile = TextBevelProfile::Round;
    QColor sideColor;  // invalid = the front colour, darkened
    QColor bevelColor; // invalid = the front colour, slightly darkened
    double metallic = 0.0;
    double roughness = 0.45;
    // The key light, like the one a model clip had before it got four: where it comes from
    // (degrees; yaw swings it to the right, pitch lifts it) and how bright it is.
    double lightYaw = 30.0;
    double lightPitch = 20.0;
    double lightIntensity = 1.0;
    double ambient = 0.35;

    QColor sideFor(const QColor &front) const;
    QColor bevelFor(const QColor &front) const;

    bool operator==(const TextSolid &) const = default;
};

// Every key, written only when the solid differs from the default.
QJsonObject textSolidToJson(const TextSolid &solid);
[[nodiscard]] Expected<TextSolid> textSolidFromJson(const QJsonObject &o);

} // namespace drift
