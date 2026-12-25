#include "engine/compositor/LensPass.h"

#include <QByteArray>
#include <QOpenGLExtraFunctions>
#include <QOpenGLShaderProgram>
#include <QString>

#include <cmath>
#include <utility>

namespace drift::gl {

namespace {

constexpr int kGatherTaps = 32;
constexpr int kReachTaps = 16;

// What every lens pass shares: the layer, its depth and the blur a pixel of it gets.
constexpr const char *kLensCommon = R"(
uniform sampler2D u_source;
uniform float u_sourcePremul;
uniform highp sampler2D u_depth;
uniform float u_hasDepth;
uniform vec4 u_inverseDepth;
uniform float u_emptyInverse;
uniform vec2 u_pad;
uniform vec2 u_canvas;
uniform float u_focus;
uniform float u_cocScale;
uniform float u_maxRadius;

// Nearest, premultiplied: bilinear taps of straight colour would darken the edges.
vec4 sourceAt(vec2 sourcePx) {
    ivec2 size = textureSize(u_source, 0);
    ivec2 p = clamp(ivec2(floor(sourcePx)), ivec2(0), size - 1);
    vec4 c = texelFetch(u_source, p, 0);
    return u_sourcePremul > 0.5 ? c : vec4(c.rgb * c.a, c.a);
}

// Over 0 to 16777215. The renderers write 16777214 where they drew no depth.
float windowDepthAt(vec2 canvasPx) {
    if (any(lessThan(canvasPx, vec2(0.0))) || any(greaterThanEqual(canvasPx, u_canvas)))
        return 16777214.0;
    vec3 b = floor(texelFetch(u_depth, ivec2(floor(canvasPx)), 0).rgb * 255.0 + 0.5);
    return b.r * 65536.0 + b.g * 256.0 + b.b;
}

// 1/z at a source px that has colour.
float inverseDepthAt(vec2 sourcePx) {
    vec2 canvasPx = sourcePx - u_pad;
    float inv = dot(u_inverseDepth.xyz, vec3(canvasPx, 1.0));
    if (u_hasDepth < 0.5)
        return inv;
    float d = windowDepthAt(canvasPx);
    if (d >= 16777214.0) {
        for (int i = 0; i < 9; ++i)
            d = min(d, windowDepthAt(canvasPx + vec2(float(i % 3) - 1.0, float(i / 3) - 1.0)));
        if (d >= 16777214.0)
            return u_emptyInverse;
    }
    return inv + u_inverseDepth.w * (d / 16777215.0);
}

// Blur radius in px at a source px. Affine in 1/z, so it stays finite wherever the plane is.
float cocAt(vec2 sourcePx) {
    return min(0.5 * u_cocScale * abs(1.0 - u_focus * inverseDepthAt(sourcePx)), u_maxRadius);
}
)";

// Full size. Straight colour, since the curve is not linear in premultiplied one.
constexpr const char *kLensFogMain = R"(
uniform vec3 u_fogColor; // linear
uniform float u_fogStart;
uniform float u_fogDensity; // per px
out vec4 fragColor;
vec3 toLinear(vec3 c) {
    return mix(pow((c + 0.055) / 1.055, vec3(2.4)), c / 12.92, vec3(lessThanEqual(c, vec3(0.04045))));
}
vec3 toDisplay(vec3 c) {
    return mix(1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, c * 12.92, vec3(lessThanEqual(c, vec3(0.0031308))));
}
void main() {
    vec4 picture = sourceAt(gl_FragCoord.xy);
    fragColor = picture;
    if (picture.a <= 0.0)
        return;
    // A plane crossing the eye has 1/z <= 0 only where it is not seen.
    float z = 1.0 / max(inverseDepthAt(gl_FragCoord.xy), 1e-7);
    float fog = 1.0 - exp(-u_fogDensity * max(z - u_fogStart, 0.0));
    if (fog < 0.5 / 255.0)
        return;
    vec3 colour = toLinear(clamp(picture.rgb / picture.a, 0.0, 1.0));
    fragColor.rgb = toDisplay(mix(colour, u_fogColor, fog)) * picture.a;
}
)";

// Half size. r: the pixel's own blur radius, g: how far the gather has to reach, both over
// u_maxRadius. With a plane or a constant the depth is defined under transparent pixels too, so
// the own radius already reaches past the layer's edge; a rendered depth is not, so there the
// pixel also looks for neighbours whose blur spreads onto it.
constexpr const char *kLensCocMain = R"(
out vec4 fragColor;
void main() {
    vec2 centre = gl_FragCoord.xy * 2.0;
    float own = 0.0;
    for (int i = 0; i < 4; ++i) {
        vec2 p = centre + vec2(float(i % 2) - 0.5, float(i / 2) - 0.5);
        if (u_hasDepth < 0.5 || sourceAt(p).a > 0.0)
            own = max(own, cocAt(p));
    }
    float reach = own;
    if (u_hasDepth > 0.5) {
        for (int i = 0; i < kReachTaps; ++i) {
            vec2 o = kReach[i] * u_maxRadius;
            vec2 p = centre + o;
            if (sourceAt(p).a > 0.0) {
                float c = cocAt(p);
                if (c >= length(o))
                    reach = max(reach, c);
            }
        }
    }
    fragColor = vec4(own / u_maxRadius, reach / u_maxRadius, 0.0, 1.0);
}
)";

// Half size. Gathers the taps whose own blur covers this pixel, each at the weight of its disc
// (1 / r^2), so a sharp pixel does not bleed into the blurred ones around it. Transparent taps
// stand for empty space at this pixel's radius: that is what lets the alpha fall off at an edge.
constexpr const char *kLensGatherMain = R"(
uniform sampler2D u_coc;
out vec4 fragColor;
void main() {
    vec2 centre = gl_FragCoord.xy * 2.0;
    vec4 middle = 0.25 * (sourceAt(centre + vec2(-0.5, -0.5)) + sourceAt(centre + vec2(0.5, -0.5))
                          + sourceAt(centre + vec2(-0.5, 0.5)) + sourceAt(centre + vec2(0.5, 0.5)));
    vec2 coc = texelFetch(u_coc, ivec2(gl_FragCoord.xy), 0).rg * u_maxRadius;
    float radius = coc.y;
    if (radius < 0.5) {
        fragColor = middle;
        return;
    }
    float emptyWeight = 1.0 / (radius * radius);
    float w = middle.a > 0.0 ? 1.0 / max(coc.x * coc.x, 0.25) : emptyWeight;
    vec4 sum = middle * w;
    float total = w;
    ivec2 cocSize = textureSize(u_coc, 0);
    for (int i = 0; i < kGatherTaps; ++i) {
        vec2 o = kSpiral[i] * radius;
        vec2 p = centre + o;
        vec4 c = sourceAt(p);
        float weight = emptyWeight;
        if (c.a > 0.0) {
            float r = texelFetch(u_coc, clamp(ivec2(floor(p * 0.5)), ivec2(0), cocSize - 1), 0).r * u_maxRadius;
            weight = r + 0.5 >= length(o) ? 1.0 / max(r * r, 0.25) : 0.0;
        }
        sum += c * weight;
        total += weight;
    }
    fragColor = sum / total;
}
)";

// Full size. Mixes the sharp picture and the blurred one by the blur radius; under the sharp limit
// the sharp pixel is written untouched.
constexpr const char *kLensCombineMain = R"(
uniform sampler2D u_coc;
uniform sampler2D u_blurred;
uniform float u_sharpRadius;
uniform float u_blend;
out vec4 fragColor;
void main() {
    vec4 sharp = sourceAt(gl_FragCoord.xy);
    ivec2 cocSize = textureSize(u_coc, 0);
    float reach = texelFetch(u_coc, clamp(ivec2(gl_FragCoord.xy * 0.5), ivec2(0), cocSize - 1), 0).g * u_maxRadius;
    float own = u_hasDepth < 0.5 || sharp.a > 0.0 ? cocAt(gl_FragCoord.xy) : 0.0;
    float t = clamp((max(own, reach) - u_sharpRadius) / u_blend, 0.0, 1.0);
    if (t <= 0.0) {
        fragColor = sharp;
        return;
    }
    vec4 blurred = texture(u_blurred, gl_FragCoord.xy * 0.5 / vec2(cocSize));
    fragColor = mix(sharp, blurred, t);
}
)";

QByteArray vec2Array(const char *name, int count, const auto &point)
{
    QByteArray out = QByteArray("const vec2 ") + name + "[" + QByteArray::number(count) + "] = vec2[" + QByteArray::number(count)
           + "](";
    for (int i = 0; i < count; ++i) {
        const auto [x, y] = point(i);
        out += (i ? ", " : "") + QByteArray("vec2(") + QByteArray::number(x, 'f', 6) + ", " + QByteArray::number(y, 'f', 6)
               + ")";
    }
    return out + ");\n";
}

// The tap patterns are written into the source as constants, so every platform blurs with the same
// taps whatever its trigonometry rounds to.
QByteArray lensShader(const char *main)
{
    QByteArray out("#version 330 core\n");
    out += "const int kGatherTaps = " + QByteArray::number(kGatherTaps) + ";\n";
    out += "const int kReachTaps = " + QByteArray::number(kReachTaps) + ";\n";
    // A Vogel spiral over the unit disc: even coverage at any tap count.
    out += vec2Array("kSpiral", kGatherTaps, [](int i) {
        const double r = std::sqrt((i + 0.5) / kGatherTaps);
        const double a = i * 2.399963229728653;
        return std::pair{r * std::cos(a), r * std::sin(a)};
    });
    // Four rings from near to the full radius, four directions each, turned between rings.
    out += vec2Array("kReach", kReachTaps, [](int i) {
        constexpr double radii[] = {0.08, 0.2, 0.45, 0.9};
        const int ring = i / 4;
        const double a = (i % 4) * 1.5707963267948966 + ring * 0.39269908169872414;
        return std::pair{radii[ring] * std::cos(a), radii[ring] * std::sin(a)};
    });
    return out + kLensCommon + main;
}

const char *fogSource()
{
    static const QByteArray source = lensShader(kLensFogMain);
    return source.constData();
}

const char *cocSource()
{
    static const QByteArray source = lensShader(kLensCocMain);
    return source.constData();
}

const char *gatherSource()
{
    static const QByteArray source = lensShader(kLensGatherMain);
    return source.constData();
}

const char *combineSource()
{
    static const QByteArray source = lensShader(kLensCombineMain);
    return source.constData();
}

void setFilter(QOpenGLExtraFunctions *gl, GLuint texture, GLint filter)
{
    gl->glBindTexture(GL_TEXTURE_2D, texture);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
}

void setLensUniforms(QOpenGLShaderProgram *program, bool premultiplied, QPoint pad, const QSize &canvas,
                     const SceneLens &lens, const LensDepth &depth)
{
    program->setUniformValue("u_source", 0);
    program->setUniformValue("u_depth", 1);
    program->setUniformValue("u_sourcePremul", premultiplied ? 1.f : 0.f);
    program->setUniformValue("u_hasDepth", depth.depthTexture ? 1.f : 0.f);
    program->setUniformValue("u_inverseDepth", depth.inverseDepth);
    program->setUniformValue("u_emptyInverse", depth.emptyInverse);
    program->setUniformValue("u_pad", QVector2D(pad));
    program->setUniformValue("u_canvas", QVector2D(float(canvas.width()), float(canvas.height())));
    program->setUniformValue("u_focus", float(lens.focusDistance));
    program->setUniformValue("u_cocScale", float(lens.cocScale));
    program->setUniformValue("u_maxRadius", float(lensMaxRadius(lens)));
}

void drawLensPass(GlRuntime &rt, QOpenGLExtraFunctions *gl, QOpenGLShaderProgram *program, GlTarget &target)
{
    target.fbo->bind();
    gl->glViewport(0, 0, target.width, target.height);
    gl->glBindVertexArray(rt.vao);
    gl->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    gl->glBindVertexArray(0);
    program->release();
    target.fbo->release();
}

} // namespace

double lensMaxRadius(const SceneLens &lens)
{
    return lens.frameHeight / 30.0;
}

QVector4D lensInverseDepthFromWindow(const QMatrix4x4 &drawViewProjection, const QMatrix4x4 &cameraViewProjection)
{
    // The draw's z row is a mix of its w row and the constant one, z = alpha w + beta, which every
    // eyeProjection-based view is. Window depth d = (z / w + 1) / 2, so 1/w = (2d - 1 - alpha) / beta.
    const QVector4D zRow = drawViewProjection.row(2);
    const QVector4D wRow = drawViewProjection.row(3);
    const double wLength2 = QVector3D::dotProduct(wRow.toVector3D(), wRow.toVector3D());
    const double perWorldPx = cameraViewProjection.row(3).toVector3D().length();
    if (wLength2 <= 0.0)
        return {};
    const double alpha = QVector3D::dotProduct(zRow.toVector3D(), wRow.toVector3D()) / wLength2;
    const double beta = zRow.w() - alpha * wRow.w();
    if (std::abs(beta) < 1e-12)
        return {};
    // The camera's w grows by perWorldPx per px of view depth: 1/z = perWorldPx / w.
    const double scale = perWorldPx / beta;
    return QVector4D(0.f, 0.f, float(-(1.0 + alpha) * scale), float(2.0 * scale));
}

QVector3D lensInverseDepthOfPlane(const QMatrix4x4 &plane, const QMatrix4x4 &cameraViewProjection)
{
    // (s, t, 1) -> (x w, y w, w) is a homography H; (s, t, 1) = w H^-1 (x, y, 1), and the third
    // component of that says 1 / w = (row 3 of H^-1) . (x, y, 1). Row 3 of H^-1 is (h0 x h1) / det.
    const QVector3D h0(plane(0, 0), plane(1, 0), plane(3, 0));
    const QVector3D h1(plane(0, 1), plane(1, 1), plane(3, 1));
    const QVector3D h2(plane(0, 3), plane(1, 3), plane(3, 3));
    const QVector3D cross = QVector3D::crossProduct(h0, h1);
    const double det = QVector3D::dotProduct(cross, h2);
    if (std::abs(det) < 1e-12)
        return {};
    return cross * float(cameraViewProjection.row(3).toVector3D().length() / det);
}

double lensViewDepth(const QVector4D &cameraHomogeneous, const QMatrix4x4 &cameraViewProjection)
{
    return cameraHomogeneous.w() / cameraViewProjection.row(3).toVector3D().length();
}

GlTarget applyFog(GlRuntime &rt, QOpenGLExtraFunctions *gl, const GlTarget &picture, bool premultiplied,
                  QPoint pad, const QSize &canvas, const SceneLens &lens, const LensDepth &depth)
{
    QOpenGLShaderProgram *fog = rt.builtinProgram(QStringLiteral("__lens_fog__"), kQuadVertexShader, fogSource());
    if (!fog || !picture.isValid())
        return {};
    GlTarget out = rt.acquireTarget(picture.width, picture.height);
    if (!out.isValid())
        return {};

    gl->glDisable(GL_BLEND);
    gl->glActiveTexture(GL_TEXTURE1);
    gl->glBindTexture(GL_TEXTURE_2D, depth.depthTexture);
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, picture.texture());
    const auto toLinear = [](double c) { return float(c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4)); };
    fog->bind();
    setLensUniforms(fog, premultiplied, pad, canvas, lens, depth);
    fog->setUniformValue("u_fogColor", QVector3D(toLinear(lens.fogColor.redF()), toLinear(lens.fogColor.greenF()),
                                                 toLinear(lens.fogColor.blueF())));
    fog->setUniformValue("u_fogStart", float(lens.fogStart));
    fog->setUniformValue("u_fogDensity", float(lens.fogDensity / lens.frameHeight));
    drawLensPass(rt, gl, fog, out);
    gl->glActiveTexture(GL_TEXTURE1);
    gl->glBindTexture(GL_TEXTURE_2D, 0);
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, 0);
    out.premultiplied = true;
    return out;
}

GlTarget applyLens(GlRuntime &rt, QOpenGLExtraFunctions *gl, const GlTarget &picture, bool premultiplied,
                   QPoint pad, const QSize &canvas, const SceneLens &lens, const LensDepth &depth)
{
    QOpenGLShaderProgram *coc = rt.builtinProgram(QStringLiteral("__lens_coc__"), kQuadVertexShader, cocSource());
    QOpenGLShaderProgram *gather =
        rt.builtinProgram(QStringLiteral("__lens_gather__"), kQuadVertexShader, gatherSource());
    QOpenGLShaderProgram *combine =
        rt.builtinProgram(QStringLiteral("__lens_combine__"), kQuadVertexShader, combineSource());
    if (!coc || !gather || !combine || !picture.isValid())
        return {};

    const QSize half((picture.width + 1) / 2, (picture.height + 1) / 2);
    GlTarget cocTarget = rt.acquireTarget(half.width(), half.height());
    GlTarget blurred = rt.acquireTarget(half.width(), half.height());
    GlTarget out = rt.acquireTarget(picture.width, picture.height);
    if (!cocTarget.isValid() || !blurred.isValid() || !out.isValid()) {
        rt.releaseTarget(std::move(cocTarget));
        rt.releaseTarget(std::move(blurred));
        rt.releaseTarget(std::move(out));
        return {};
    }

    const auto setCommon = [&](QOpenGLShaderProgram *program) {
        setLensUniforms(program, premultiplied, pad, canvas, lens, depth);
    };
    const auto run = [&](QOpenGLShaderProgram *program, GlTarget &target) { drawLensPass(rt, gl, program, target); };

    gl->glDisable(GL_BLEND);
    gl->glActiveTexture(GL_TEXTURE1);
    gl->glBindTexture(GL_TEXTURE_2D, depth.depthTexture);
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, picture.texture());

    coc->bind();
    setCommon(coc);
    run(coc, cocTarget);

    gather->bind();
    setCommon(gather);
    gather->setUniformValue("u_coc", 2);
    gl->glActiveTexture(GL_TEXTURE2);
    gl->glBindTexture(GL_TEXTURE_2D, cocTarget.texture());
    gl->glActiveTexture(GL_TEXTURE0);
    run(gather, blurred);

    combine->bind();
    setCommon(combine);
    combine->setUniformValue("u_coc", 2);
    combine->setUniformValue("u_blurred", 3);
    // Diameter limit -> radius; the mix then reaches the blurred picture over 1 px of a 1080 frame.
    combine->setUniformValue("u_sharpRadius", float(kLensSharpBlur1080 * lens.frameHeight / 1080.0 * 0.5));
    combine->setUniformValue("u_blend", float(lens.frameHeight / 1080.0));
    gl->glActiveTexture(GL_TEXTURE3);
    setFilter(gl, blurred.texture(), GL_LINEAR);
    gl->glActiveTexture(GL_TEXTURE0);
    run(combine, out);

    // Pool targets are handed out nearest; leave this one as it came.
    gl->glActiveTexture(GL_TEXTURE3);
    setFilter(gl, blurred.texture(), GL_NEAREST);
    gl->glBindTexture(GL_TEXTURE_2D, 0);
    gl->glActiveTexture(GL_TEXTURE2);
    gl->glBindTexture(GL_TEXTURE_2D, 0);
    gl->glActiveTexture(GL_TEXTURE1);
    gl->glBindTexture(GL_TEXTURE_2D, 0);
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, 0);

    rt.releaseTarget(std::move(cocTarget));
    rt.releaseTarget(std::move(blurred));
    out.premultiplied = true;
    return out;
}

} // namespace drift::gl
