#include "app/scenegraph/SceneEmit.h"
#include "app/scenegraph/SceneRegistry.h"

namespace drift::scenegraph {

// A layout is {m = mat4 buffer, colors = vec4 buffer or nil}, and a field a function from a buffer of
// places to one weight for each.

namespace {

QString id(const char *name)
{
    return QString::fromLatin1(name);
}

QString flag(EmitContext &c, const char *option)
{
    return QLatin1String(option) + (c.option(id(option)).toBool() ? QStringLiteral(" = true") : QStringLiteral(" = false"));
}

QString quotedId(const EmitContext &c)
{
    return QLatin1Char('"') + c.id() + QLatin1Char('"');
}

QString count(EmitContext &c, std::initializer_list<const char *> inputs)
{
    c.use(Helper::ClonesCount);
    QString out = QStringLiteral("clones_count(") + quotedId(c);
    for (const char *input : inputs)
        out += QStringLiteral(", ") + c.raw(id(input));
    return out + QLatin1Char(')');
}

// Clips of one scene differ by their seed.
QString seed(EmitContext &c)
{
    return QStringLiteral("seed = seed + ") + c.number(id("seed"));
}

QString changes(EmitContext &c)
{
    return QStringLiteral("position = ") + c.vec3(id("position")) + QStringLiteral(", rotation = ") + c.vec3(id("rotation"))
           + QStringLiteral(", scale = ") + c.vec3(id("scale"));
}

// The last arguments of every effector.
QString weight(EmitContext &c, const QString &strength)
{
    const QString field = c.wire(id("field"));
    return strength + (field.isEmpty() ? QString() : QStringLiteral(", ") + field) + QLatin1Char(')');
}

void assignMoved(EmitContext &c, const char *effect, const QString &options)
{
    const bool random = qstrcmp(effect, "clone.plain") != 0 && qstrcmp(effect, "clone.step") != 0;
    // The order of random turns cannot be seen.
    c.use(random ? Helper::ClonesMoved : Helper::ClonesTurned);
    c.assign((random ? QStringLiteral("clones_moved(") : QStringLiteral("clones_turned(")) + QLatin1String(effect) + QStringLiteral(", ")
             + c.clones(id("clones")) + QStringLiteral(", {") + options + QStringLiteral("}, ") + weight(c, c.number(id("strength"))));
}

void assignField(EmitContext &c, const QString &call)
{
    QString out = QStringLiteral("  return ") + call;
    if (c.option(id("invert")).toBool())
        out += QStringLiteral(":mul(-1):add(1)");
    if (c.wired(id("and")))
        out += QStringLiteral(":mul(") + c.wire(id("and")) + QStringLiteral("(b))");
    c.assign(QStringLiteral("function(b)"));
    c.add(out);
    c.add(QStringLiteral("end"));
}

QString falloff(EmitContext &c)
{
    return QStringLiteral("{inner = ") + c.bounded(id("inner")) + QStringLiteral(", ") + flag(c, "smooth") + QStringLiteral("})");
}

void assignDeformed(EmitContext &c, const QString &call)
{
    const QString source = c.geometry(id("geometry"));
    if (source.isEmpty()) {
        c.assign(QStringLiteral("{}"));
        return;
    }
    c.use(Helper::Deformed);
    c.assign(QStringLiteral("deformed(") + quotedId(c) + QStringLiteral(", ") + source + QStringLiteral(", ")
             + luaString(c.option(id("axis")).toString()) + (c.option(id("flip")).toBool() ? QStringLiteral(", true, ") : QStringLiteral(", false, "))
             + c.number(id("from")) + QStringLiteral(", ") + c.number(id("to")) + QStringLiteral(", function(mesh, range)"));
    c.add(QStringLiteral("  mesh:") + call + QStringLiteral(", range)"));
    c.add(QStringLiteral("end)"));
}

} // namespace

// --- layouts ------------------------------------------------------------------------------------------

void emitCloneGrid(EmitContext &c)
{
    c.assign(QStringLiteral("{m = clone.grid({") + count(c, {"columns", "rows", "layers"}) + QStringLiteral("}, ") + c.vec3(id("spacing"))
             + QStringLiteral(")}"));
}

void emitCloneRow(EmitContext &c)
{
    c.assign(QStringLiteral("{m = clone.linear(") + count(c, {"count"}) + QStringLiteral(", ") + c.vec3(id("step")) + QStringLiteral(")}"));
}

void emitCloneRing(EmitContext &c)
{
    c.assign(QStringLiteral("{m = clone.radial(") + count(c, {"count"}) + QStringLiteral(", ") + c.number(id("radius"))
             + QStringLiteral(", {start = math.rad(") + c.number(id("start")) + QStringLiteral("), sweep = math.rad(") + c.number(id("sweep"))
             + QStringLiteral("), ") + flag(c, "align") + QStringLiteral("})}"));
}

void emitCloneSurface(EmitContext &c)
{
    const QString source = c.geometry(id("geometry"));
    if (source.isEmpty()) {
        c.assign(QStringLiteral("{m = buf.new(\"mat4\", 0)}"));
        return;
    }
    c.use(Helper::ClonesSurface);
    c.assign(QStringLiteral("clones_surface(") + quotedId(c) + QStringLiteral(", ") + source + QStringLiteral(", ") + count(c, {"count"})
             + QStringLiteral(", {") + seed(c) + QStringLiteral(", ") + flag(c, "align") + QStringLiteral("})"));
}

void emitClonePath(EmitContext &c)
{
    const QString points = c.geometry(id("points"));
    if (points.isEmpty()) {
        c.assign(QStringLiteral("{m = buf.new(\"mat4\", 0)}"));
        return;
    }
    c.use(Helper::ClonesPath);
    c.assign(QStringLiteral("clones_path(") + points + QStringLiteral(", ") + count(c, {"count"}) + QStringLiteral(", {offset = ")
             + c.number(id("offset")) + QStringLiteral(", ") + flag(c, "align") + QStringLiteral(", ") + flag(c, "closed")
             + QStringLiteral(", ") + flag(c, "loop") + QStringLiteral("})"));
}

void emitCloner(EmitContext &c)
{
    const QString source = c.geometry(id("geometry"));
    if (source.isEmpty() || !c.wired(id("clones"))) {
        assignEach(c, source, {});
        return;
    }
    c.use(Helper::Cloned);
    c.assign(QStringLiteral("cloned(") + quotedId(c) + QStringLiteral(", ") + source + QStringLiteral(", ") + c.clones(id("clones"))
             + QLatin1Char(')'));
}

// --- effectors ----------------------------------------------------------------------------------------

void emitPlainEffector(EmitContext &c)
{
    assignMoved(c, "clone.plain", changes(c));
}

void emitStepEffector(EmitContext &c)
{
    assignMoved(c, "clone.step", changes(c));
}

void emitRandomEffector(EmitContext &c)
{
    assignMoved(c, "clone.random", changes(c) + QStringLiteral(", ") + seed(c));
}

void emitNoiseEffector(EmitContext &c)
{
    const QString kind = c.option(id("kind")).toString();
    QString options = changes(c) + QStringLiteral(", freq = 1 / ") + c.bounded(id("size"));
    if (kind != QLatin1String("simplex"))
        options += QStringLiteral(", octaves = ") + c.number(id("octaves"));
    assignMoved(c, "clone.noise", options + QStringLiteral(", offset = ") + c.vec3(id("offset")) + QStringLiteral(", kind = ") + luaString(kind));
}

void emitColorEffector(EmitContext &c)
{
    c.use(Helper::ClonesTinted);
    c.assign(QStringLiteral("clones_tinted(") + c.clones(id("clones")) + QStringLiteral(", ") + c.color(id("color")) + QStringLiteral(", ")
             + weight(c, c.bounded(id("strength"))));
}

// --- fields -------------------------------------------------------------------------------------------

void emitSphereField(EmitContext &c)
{
    assignField(c, QStringLiteral("field.sphere(b, ") + c.vec3(id("center")) + QStringLiteral(", ") + c.bounded(id("radius"))
                       + QStringLiteral(", ") + falloff(c));
}

void emitBoxField(EmitContext &c)
{
    c.use(Helper::Positive);
    assignField(c, QStringLiteral("field.box(b, ") + c.vec3(id("center")) + QStringLiteral(", positive(") + c.vec3(id("size"))
                       + QStringLiteral("), ") + falloff(c));
}

void emitLinearField(EmitContext &c)
{
    assignField(c, QStringLiteral("field.linear(b, ") + c.vec3(id("from")) + QStringLiteral(", ") + c.vec3(id("to")) + QStringLiteral(", {")
                       + flag(c, "smooth") + QStringLiteral("})"));
}

// --- deformers ----------------------------------------------------------------------------------------

void emitTwist(EmitContext &c)
{
    assignDeformed(c, QStringLiteral("twist(math.rad(") + c.number(id("angle")) + QLatin1Char(')'));
}

void emitBend(EmitContext &c)
{
    assignDeformed(c, QStringLiteral("bend(math.rad(") + c.number(id("angle")) + QLatin1Char(')'));
}

void emitTaper(EmitContext &c)
{
    assignDeformed(c, QStringLiteral("taper(") + c.bounded(id("scale")));
}

} // namespace drift::scenegraph
