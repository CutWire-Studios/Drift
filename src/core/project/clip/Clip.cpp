#include "core/project/clip/Clip.h"

#include "core/project/ProjectJson.h"

namespace drift {

QString clipTypeToString(ClipType v)
{
    return json::enumName(v);
}

QString textLayoutModeToString(TextLayoutMode mode)
{
    switch (mode) {
    case TextLayoutMode::AutoHeight: return QStringLiteral("autoHeight");
    case TextLayoutMode::AutoSize: return QStringLiteral("autoSize");
    case TextLayoutMode::FixedBox: break;
    }
    return QStringLiteral("fixedBox");
}

TextLayoutMode textLayoutModeFromString(const QString &mode)
{
    if (mode == QLatin1String("autoHeight"))
        return TextLayoutMode::AutoHeight;
    return mode == QLatin1String("autoSize") ? TextLayoutMode::AutoSize : TextLayoutMode::FixedBox;
}

ClipType clipTypeFromString(const QString &type)
{
    return json::enumFromName<ClipType>(type).value_or(ClipType::Video);
}

QString adjustmentKindToString(AdjustmentKind v)
{
    return json::enumName(v);
}

AdjustmentKind adjustmentKindFromString(const QString &s)
{
    return json::enumFromName<AdjustmentKind>(s).value_or(AdjustmentKind::VideoEffects);
}

QString sceneLightingToString(SceneLighting v)
{
    return json::enumName(v);
}

SceneLighting sceneLightingFromString(const QString &s)
{
    return json::enumFromName<SceneLighting>(s).value_or(SceneLighting::Off);
}

QString sceneToneMapToString(SceneToneMap v)
{
    return json::enumName(v);
}

SceneToneMap sceneToneMapFromString(const QString &s)
{
    return json::enumFromName<SceneToneMap>(s).value_or(SceneToneMap::None);
}

QString blendModeToString(BlendMode v)
{
    return json::enumName(v);
}

BlendMode blendModeFromString(const QString &s)
{
    return json::enumFromName<BlendMode>(s).value_or(BlendMode::Normal);
}

QString stabilizeModeToString(StabilizeMode v)
{
    return json::enumName(v);
}

StabilizeMode stabilizeModeFromString(const QString &s)
{
    return json::enumFromName<StabilizeMode>(s).value_or(StabilizeMode::Bake);
}

QString motionBlurQualityToString(MotionBlurQuality quality)
{
    switch (quality) {
    case MotionBlurQuality::Low:
        return QStringLiteral("low");
    case MotionBlurQuality::High:
        return QStringLiteral("high");
    case MotionBlurQuality::Auto:
        break;
    }
    return QStringLiteral("auto");
}

MotionBlurQuality motionBlurQualityFromString(const QString &quality)
{
    if (quality == QLatin1String("low"))
        return MotionBlurQuality::Low;
    if (quality == QLatin1String("high"))
        return MotionBlurQuality::High;
    return MotionBlurQuality::Auto;
}

ClipLayout clipLayoutAt(const Clip &clip, TimeUs relative, QSizeF canvas)
{
    const auto at = [relative](const KeyframeTrack<double> &track, double fallback) {
        return track.isEmpty() ? fallback : track.evaluateAt(relative);
    };
    ClipLayout layout;
    layout.frameW = clip.frameW > 0.0 ? clip.frameW : canvas.width();
    layout.frameH = clip.frameH > 0.0 ? clip.frameH : canvas.height();
    layout.posX = at(clip.positionX, canvas.width() / 2.0);
    layout.posY = at(clip.positionY, canvas.height() / 2.0);
    layout.scaleX = at(clip.scaleX, 1.0);
    layout.scaleY = at(clip.scaleY, 1.0);
    layout.anchorX = at(clip.anchorX, layout.frameW / 2.0);
    layout.anchorY = at(clip.anchorY, layout.frameH / 2.0);
    layout.rotation = at(clip.rotation, 0.0);
    return layout;
}

} // namespace drift

namespace drift::json {

template Expected<Clip> read<Clip>(QByteArrayView);
template QByteArray write<Clip>(const Clip &, bool);

} // namespace drift::json
