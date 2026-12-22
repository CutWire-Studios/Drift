#include "engine/packages/procedurals/ProceduralIncludes.h"

#include <QRegularExpression>

#include <algorithm>

namespace {

struct Builtin
{
    const char *name;
    const char *source;
};

// Cotangent frame from screen-space derivatives (after C. Schueler), so meshes need no tangents.
// The determinant's sign is applied because the frame would otherwise mirror with the render's
// flipped Y and on back faces. Green is "up" in the image, the glTF convention, while v runs down.
constexpr const char *kNormalMap = R"(vec3 driftNormalMap(vec3 n, vec3 worldPos, vec2 uv, vec3 mapSample)
{
    vec3 N = normalize(n);
    vec3 dp1 = dFdx(worldPos);
    vec3 dp2 = dFdy(worldPos);
    vec2 duv1 = dFdx(uv);
    vec2 duv2 = dFdy(uv);
    vec3 dp2perp = cross(dp2, N);
    vec3 dp1perp = cross(N, dp1);
    float side = dot(dp1, dp2perp) < 0.0 ? -1.0 : 1.0;
    vec3 T = (dp2perp * duv1.x + dp1perp * duv2.x) * side;
    vec3 B = (dp2perp * duv1.y + dp1perp * duv2.y) * side;
    float longest = max(dot(T, T), dot(B, B));
    if (longest <= 0.0)
        return N;
    float inv = inversesqrt(longest);
    vec3 m = mapSample * 2.0 - 1.0;
    return normalize(mat3(T * inv, -B * inv, N) * m);
}
)";

// The other half of setShadows() in GlProceduralRenderer.cpp. For light i, u_lightShadow[i] is
// (shadow slot or -1, depth bias, normal offset), the last two for a clip w of 1, and
// u_lightShadow[8 + i] the part of the atlas its taps may touch. w is 1 all over a directional map and
// the distance from the light in a spot's. Precision is spelled out: ES has no default for
// sampler2DShadow, and uniforms declared in both stages must agree. textureLod because the calls sit
// behind returns, where implicit derivatives are undefined.
constexpr const char *kShadow = R"(uniform highp sampler2DShadow u_shadowMap;
uniform highp mat4 u_shadowMatrix[4];
uniform highp vec4 u_lightShadow[16];
float driftShadow(int light, vec3 worldPos, vec3 normal)
{
    if (light < 0 || light >= 8)
        return 1.0;
    highp vec4 info = u_lightShadow[light];
    int slot = int(info.x);
    if (slot < 0)
        return 1.0;
    highp vec4 p = u_shadowMatrix[slot] * vec4(worldPos, 1.0);
    if (p.w <= 0.0)
        return 1.0;
    float len = length(normal);
    vec3 n = len > 0.0 ? normal / len : vec3(0.0);
    p = u_shadowMatrix[slot] * vec4(worldPos + n * info.z * p.w, 1.0);
    if (p.w <= 0.0)
        return 1.0;
    highp vec4 tile = u_lightShadow[light + 8];
    highp vec2 at = p.xy / p.w;
    if (any(lessThan(at, tile.xy)) || any(greaterThan(at, tile.zw)))
        return 1.0;
    highp float depth = clamp((p.z - info.y) / p.w, 0.0, 1.0);
    highp vec2 texel = 1.0 / vec2(textureSize(u_shadowMap, 0));
    float lit = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            highp vec2 tap = clamp(at + vec2(float(x), float(y)) * texel, tile.xy, tile.zw);
            lit += textureLod(u_shadowMap, vec3(tap, depth), 0.0);
        }
    }
    return lit / 9.0;
}
)";

constexpr Builtin kBuiltins[] = {
    {"drift/normalmap.glsl", kNormalMap},
    {"drift/shadow.glsl", kShadow},
};

// Comments become blanks; line breaks stay, so line numbers do not move.
QString stripComments(const QString &source)
{
    enum class State { Code, Line, Block };
    State state = State::Code;
    QString out;
    out.reserve(source.size());
    for (qsizetype i = 0; i < source.size(); ++i) {
        const QChar c = source.at(i);
        const QChar next = i + 1 < source.size() ? source.at(i + 1) : QChar();
        if (state == State::Code) {
            if (c == u'/' && (next == u'/' || next == u'*')) {
                state = next == u'/' ? State::Line : State::Block;
                out += u' ';
                ++i;
            } else {
                out += c;
            }
        } else if (c == u'\n') {
            // A backslash carries a // comment onto the next line.
            const bool continued = (i > 0 && source.at(i - 1) == u'\\')
                || (i > 1 && source.at(i - 1) == u'\r' && source.at(i - 2) == u'\\');
            if (state == State::Line && !continued)
                state = State::Code;
            out += c;
        } else if (state == State::Block && c == u'*' && next == u'/') {
            state = State::Code;
            ++i;
        }
    }
    return out;
}

bool isDirective(const QString &line, QLatin1StringView name)
{
    const QString trimmed = line.trimmed();
    if (!trimmed.startsWith(u'#'))
        return false;
    const QString rest = trimmed.mid(1).trimmed();
    return rest.startsWith(name) && (rest.size() == name.size() || !rest.at(name.size()).isLetterOrNumber());
}

class Expander
{
public:
    explicit Expander(const QMap<QString, QString> &packageFiles)
        : m_packageFiles(packageFiles)
    {
    }

    QStringList files;

    // `lines` is comment-free. `number` is this file's GLSL source-string number.
    Expected<QString> run(const QStringList &lines, int number)
    {
        static const QRegularExpression pattern(
            QStringLiteral(R"re(^\s*#\s*include\s*(?:"([^"]*)"|<([^>]*)>)\s*$)re"));
        const QString fileName = files.at(number);
        m_stack.append(fileName);
        QString out;
        for (qsizetype i = 0; i < lines.size(); ++i) {
            const QString &line = lines.at(i);
            const QString where = QStringLiteral("%1:%2: ").arg(fileName).arg(i + 1);
            if (number > 0 && isDirective(line, QLatin1StringView("version")))
                return std::unexpected(where + QStringLiteral("#version is not allowed in an included file"));
            if (!isDirective(line, QLatin1StringView("include"))) {
                out += line;
                if (i + 1 < lines.size())
                    out += u'\n';
                continue;
            }
            const auto match = pattern.match(line);
            if (!match.hasMatch())
                return std::unexpected(where + QStringLiteral("malformed #include"));
            const bool builtin = match.capturedStart(2) >= 0;
            const QString name = match.captured(builtin ? 2 : 1);
            if (m_stack.contains(name))
                return std::unexpected(where + QStringLiteral("include cycle through \"%1\"").arg(name));

            QString source;
            bool found = false;
            if (builtin) {
                for (const Builtin &entry : kBuiltins) {
                    if (name == QLatin1StringView(entry.name)) {
                        source = QString::fromLatin1(entry.source);
                        found = true;
                    }
                }
            } else if (const auto it = m_packageFiles.constFind(name); it != m_packageFiles.constEnd()) {
                source = *it;
                found = true;
            }
            if (!found)
                return std::unexpected(where + QStringLiteral("unknown include \"%1\"").arg(name));

            if (files.contains(name)) {
                out += u'\n'; // already there; the blank keeps the numbering
                continue;
            }
            const int child = int(files.size());
            files.append(name);
            QString body = stripComments(source);
            if (body.endsWith(u'\n'))
                body.chop(1);
            const auto expanded = run(body.split(u'\n'), child);
            if (!expanded)
                return expanded;
            // In GLSL 3.30 and ES 3.00 "#line N" numbers the line after the directive.
            out += QStringLiteral("#line 1 %1\n").arg(child) + *expanded;
            if (!out.endsWith(u'\n'))
                out += u'\n';
            out += QStringLiteral("#line %1 %2\n").arg(i + 2).arg(number);
        }
        m_stack.removeLast();
        return out;
    }

private:
    const QMap<QString, QString> &m_packageFiles;
    QStringList m_stack;
};

} // namespace

Expected<ProceduralIncludes::Expanded> ProceduralIncludes::expand(const QString &source, const QString &fileName,
                                                                  const QMap<QString, QString> &packageFiles)
{
    QStringList lines = stripComments(source).split(u'\n');
    const bool includes = std::any_of(lines.cbegin(), lines.cend(), [](const QString &line) {
        return isDirective(line, QLatin1StringView("include"));
    });
    if (!includes)
        return Expanded{source, {}};

    // The engine swaps the #version line for its own preamble, so number the file from just after
    // it (or from the top) or the preamble would shift every line.
    qsizetype first = 0;
    while (first < lines.size() && lines.at(first).trimmed().isEmpty())
        ++first;
    const bool hasVersion = first < lines.size() && isDirective(lines.at(first), QLatin1StringView("version"));

    Expander expander(packageFiles);
    expander.files.append(fileName);
    auto expanded = expander.run(lines, 0);
    if (!expanded)
        return std::unexpected(expanded.error());

    QString out = *expanded;
    if (hasVersion) {
        qsizetype at = 0;
        for (qsizetype i = 0; i <= first; ++i)
            at = out.indexOf(u'\n', at) + 1;
        out.insert(at, QStringLiteral("#line %1 0\n").arg(first + 2));
    } else {
        out.prepend(QStringLiteral("#line 1 0\n"));
    }
    return Expanded{out, expander.files};
}
