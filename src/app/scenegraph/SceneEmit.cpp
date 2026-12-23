#include "app/scenegraph/SceneEmit.h"

#include "app/scenegraph/SceneRegistry.h"
#include "engine/procedural/ProceduralMaterials.h"

#include <QCoreApplication>

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <utility>

namespace drift::scenegraph {

// --- helpers --------------------------------------------------------------------------------------

namespace {

struct HelperDef
{
    const char *source;
    QList<Helper> needs;
};

// How a glTF material becomes a drift.pbr one, and the only place that knows. drift.pbr has no
// cut-off for "mask" and no occlusion map. glTF's colour factors are linear and drift.pbr takes sRGB.
constexpr const char *kGltfMaterial = R"(local function srgb(c)
  local out = {}
  for i, x in ipairs(c) do
    if i == 4 or x > 1 then
      out[i] = x
    elseif x <= 0.0031308 then
      out[i] = x * 12.92
    else
      out[i] = 1.055 * x ^ (1 / 2.4) - 0.055
    end
  end
  return out
end
local function gltf_material(p)
  return {name = "drift.pbr", clear = p.alpha == "blend", cull = p.doubleSided and "none" or "back", uniforms = {
    baseColor = srgb(p.baseColor), metallic = p.metallic, roughness = p.roughness, emissive = srgb(p.emissive),
    baseColorTexture = p.textures.baseColor, metallicRoughnessTexture = p.textures.metallicRoughness,
    normalTexture = p.textures.normal, emissiveTexture = p.textures.emissive}}
end
)";

// Two rules keep a mesh that several nodes read intact. Part tables are never changed in place, and
// whatever writes vertices takes a copy first (baked).
const HelperDef &helperDef(Helper helper)
{
    static const HelperDef defs[int(Helper::Count)] = {
        /* Whole */ {R"(local function whole(x, low, high)
  return math.tointeger(math.max(low, math.min(high, math.floor(x + 0.5))))
end
)",
                     {}},
        /* Vec */ {R"(local function vec(n)
  return {n, n, n}
end
)",
                   {}},
        /* Copied */ {R"(local function copied(x)
  if type(x) ~= "table" then
    return x
  end
  local out = {}
  for key, value in pairs(x) do
    out[key] = copied(value)
  end
  return out
end
)",
                      {}},
        /* Scaled */ {R"(local function scaled(c, n)
  return {c[1] * n, c[2] * n, c[3] * n}
end
)",
                      {}},
        /* Faded */ {R"(local function faded(c, alpha)
  return {c[1], c[2], c[3], alpha}
end
)",
                     {}},
        /* Toward */ {R"(local function toward(from, to)
  return {to[1] - from[1], to[2] - from[2], to[3] - from[3]}
end
)",
                      {}},
        /* Rolled: the up vector turned clockwise for the viewer. */ {R"(local function rolled(eye, target, degrees)
  local x, y, z = target[1] - eye[1], target[2] - eye[2], target[3] - eye[3]
  local side, all = math.sqrt(x * x + z * z), math.sqrt(x * x + y * y + z * z)
  if side == 0 then
    return {0, -1, 0}
  end
  local c, s = math.cos(math.rad(degrees)), math.sin(math.rad(degrees))
  return {c * x * y / (side * all) + s * z / side, -c * side / all, c * y * z / (side * all) - s * x / side}
end
)",
                                                                      {}},
        /* Centred */ {R"(local function centred(t, ...)
  local out = {}
  for key, value in pairs(t) do
    out[key] = value
  end
  for _, key in ipairs({...}) do
    local p = t[key] or {0, 0, 0}
    out[key] = {p[1] + canvas.w * 0.5, p[2] + canvas.h * 0.5, p[3]}
  end
  return out
end
)",
                       {}},
        /* Sampled */ {R"(local function sampled(kind, p, frequency, octaves)
  return kind(p[1] * frequency, p[2] * frequency, p[3] * frequency, octaves)
end
)",
                       {}},
        /* Remap */ {R"(local function remap(x, from_min, from_max, to_min, to_max, clamp)
  if from_min == from_max then
    return to_min
  end
  local t = (x - from_min) / (from_max - from_min)
  if clamp then
    t = math.max(0, math.min(1, t))
  end
  return to_min + (to_max - to_min) * t
end
)",
                     {}},
        /* Part */ {R"(local function part(id, mesh, material, m)
  return {{mesh = mesh, material = material, m = m, trace = {id, false, false}}}
end
)",
                    {}},
        /* Each */ {R"(local function each(id, parts, fn)
  local out = {}
  for i, a in ipairs(parts) do
    out[i] = fn({mesh = a.mesh, material = a.material, m = a.m, trace = {id, false, a.trace}})
  end
  return out
end
)",
                    {}},
        /* Join */ {R"(local function join(...)
  local out = {}
  for _, parts in ipairs({...}) do
    table.move(parts, 1, #parts, #out + 1, out)
  end
  return out
end
)",
                    {}},
        /* Baked */ {R"(local function baked(a)
  local mesh = a.mesh:copy()
  if a.m then
    mesh:transform(a.m)
    a.m = nil
  end
  return mesh
end
)",
                     {}},
        /* Smooth */ {R"(local function smooth(mesh)
  if mesh:topology() == "triangles" then
    mesh:recomputeNormals()
  end
end
)",
                      {}},
        /* Placed */ {R"(local function placed(t, r, s)
  return mat.translate(t[1], t[2], t[3]) * mat.rotate(math.rad(r[1]), 0, 0) * mat.rotate(0, math.rad(r[2]), 0)
    * mat.rotate(0, 0, math.rad(r[3])) * mat.scale(s[1], s[2], s[3])
end
)",
                      {}},
        /* Move */ {R"(local function move(a, t)
  a.m = a.m and t * a.m or t
  a.trace[2] = t
  return a
end
)",
                    {}},
        /* Positions */ {R"(local function positions(parts)
  if #parts == 0 then
    return buf.new("vec3", 0)
  end
  local out = {}
  for i, a in ipairs(parts) do
    out[i] = baked({mesh = a.mesh, m = a.m}):get("position")
  end
  if #out == 1 then
    return out[1]
  end
  for i, p in ipairs(out) do
    out[i] = geo.points(p)
  end
  return geo.merge(table.unpack(out)):get("position")
end
)",
                         {Helper::Baked}},
        /* GltfMaterial */ {kGltfMaterial, {}},
        /* Model */ {R"(local function model(id, file, size)
  local out = {}
  for i, p in ipairs(geo.model(file)) do
    out[i] = {mesh = p.mesh, material = gltf_material(p), m = mat.scale(size), trace = {id, false, false}}
  end
  return out
end
)",
                     {Helper::GltfMaterial}},
        /* TextParts */ {R"(local function text_parts(id, front, side, bevel)
  local materials = {front = front, side = side or front, bevel = bevel or front}
  local out = {}
  for i, p in ipairs(geo.text(id)) do
    out[i] = {mesh = p.mesh, material = materials[p.role], trace = {id, false, false}}
  end
  return out
end
)",
                         {}},
        /* Unshared */ {R"(local function unshared(id, parts)
  return each(id, parts, function(a)
    a.mesh = baked(a)
    a.material = copied(a.material)
    return a
  end)
end
)",
                        {Helper::Each, Helper::Baked, Helper::Copied}},
        /* AsValue */ {R"(local function as_value(output, kind, x)
  if kind == "number" and type(x) == "number" then
    return x + 0.0
  elseif kind == "bool" and type(x) == "boolean" then
    return x
  elseif kind == "points" and type(x) == "userdata" and tostring(x):sub(1, 12) == "buffer<vec3>" then
    return x
  elseif (kind == "vec3" or kind == "color") and type(x) == "table" then
    local a, b, c = x[1] or x.x, x[2] or x.y, x[3] or x.z
    if type(a) == "number" and type(b) == "number" and type(c) == "number" then
      return {a, b, c}
    end
  elseif kind == "material" and type(x) == "table" and type(x.name) == "string" then
    return x
  elseif (kind == "light" or kind == "environment" or kind == "camera") and type(x) == "table" then
    return x
  end
  error("the output '" .. output .. "' is not a " .. kind)
end
)",
                       {}},
        /* AsGeometry */ {R"(local function as_geometry(id, x)
  local function is_mesh(m)
    return type(m) == "userdata" and tostring(m):sub(1, 5) == "mesh["
  end
  if is_mesh(x) then
    x = {{mesh = x}}
  elseif type(x) ~= "table" then
    error("a geometry output must be a mesh or a list of parts, not a " .. type(x))
  elseif is_mesh(x.mesh) then
    x = {x}
  end
  local out = {}
  for i, a in ipairs(x) do
    if type(a) ~= "table" or not is_mesh(a.mesh) then
      error("part " .. i .. " of a geometry output has no mesh")
    end
    if a.mesh:count() > 0 then
      local trace = type(a.trace) == "table" and a.trace or {id, false, false}
      out[#out + 1] = {mesh = a.mesh, material = a.material, m = a.m, trace = trace}
    end
  end
  return out
end
)",
                          {}},
        /* Draw */ {R"(local function draw(parts)
  local root = mat.translate(canvas.w * 0.5, canvas.h * 0.5, 0)
  for _, clear in ipairs({false, true}) do
    for _, a in ipairs(parts) do
      local s = a.material or {name = "drift.pbr"}
      if (s.clear or false) == clear then
        scene:add(a.mesh, s.name, s.uniforms, {transform = a.m and root * a.m or root, cull = s.cull, trace = a.trace})
      end
    end
  end
end
)",
                    {}},
    };
    return defs[int(helper)];
}

QString text(const char *s)
{
    return QString::fromLatin1(s);
}

} // namespace

QByteArray helperSource(Helper helper)
{
    return helperDef(helper).source;
}

// --- expressions ------------------------------------------------------------------------------------

QString luaString(const QString &s)
{
    QByteArray out = "\"";
    const QByteArray utf8 = s.toUtf8();
    for (const char c : utf8) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte < 32 || byte == 127) {
            out += '\\';
            out += QByteArray::number(int(byte)).rightJustified(3, '0');
        } else {
            if (c == '"' || c == '\\')
                out += '\\';
            out += c;
        }
    }
    return QString::fromUtf8(out + '"');
}

QString luaVector(const QString &x, const QString &y, const QString &z)
{
    return QLatin1Char('{') + x + QStringLiteral(", ") + y + QStringLiteral(", ") + z + QLatin1Char('}');
}

QString luaOutput(const SceneNode &node, const QList<SocketDef> &outputs, const QString &output)
{
    if (outputs.size() < 2)
        return QStringLiteral("v.") + node.id;
    return QStringLiteral("v[\"") + node.id + QLatin1Char('.') + output + QStringLiteral("\"]");
}

namespace {

QString param(const QString &key)
{
    return QStringLiteral("params.") + key;
}

// A colour channel or a product of two inputs: enough digits for 8 bits, and no 0.30980392156862746.
QString channel(double value)
{
    return formatNumber(std::round(value * 10000.0) / 10000.0);
}

std::array<double, 3> rgb(const QString &hex)
{
    std::array<double, 3> out{};
    for (int i = 0; i < 3; ++i)
        out[std::size_t(i)] = hex.sliced(1 + i * 2, 2).toInt(nullptr, 16) / 255.0;
    return out;
}

QString withPoint(double value)
{
    QString s = formatNumber(value);
    if (!s.contains(QLatin1Char('.')) && !s.contains(QLatin1Char('e')))
        s += QStringLiteral(".0");
    return value < 0 ? QLatin1Char('(') + s + QLatin1Char(')') : s;
}

} // namespace

const SocketDef &EmitContext::input(const QString &id) const
{
    const auto it = std::find_if(inputs.begin(), inputs.end(), [&](const SocketDef &s) { return s.id == id; });
    Q_ASSERT(it != inputs.end());
    return *it;
}

bool EmitContext::untouched(const QString &id) const
{
    return !wired(id) && !exposedKeys.contains(id) && inputValue(*node, input(id)) == input(id).def;
}

std::optional<double> EmitContext::literal(const QString &id) const
{
    if (wired(id) || exposedKeys.contains(id))
        return std::nullopt;
    return inputValue(*node, input(id)).toDouble();
}

QString EmitContext::number(const QString &id)
{
    if (const std::optional<double> value = literal(id))
        return formatNumber(*value);
    const QString source = wired(id) ? wire(id) : param(exposedKeys.value(id));
    const SocketDef &socket = input(id);
    if (!socket.integer)
        return source;
    use(Helper::Whole);
    return QStringLiteral("whole(") + source + QStringLiteral(", ") + formatNumber(socket.min) + QStringLiteral(", ")
           + formatNumber(socket.max) + QLatin1Char(')');
}

QString EmitContext::bounded(const QString &id)
{
    QString out = number(id);
    if (literal(id))
        return out;
    const SocketDef &socket = input(id);
    // The limit comes first, so that not-a-number gives the limit.
    if (std::isfinite(socket.max))
        out = QStringLiteral("math.min(") + formatNumber(socket.max) + QStringLiteral(", ") + out + QLatin1Char(')');
    return QStringLiteral("math.max(") + formatNumber(socket.min) + QStringLiteral(", ") + out + QLatin1Char(')');
}

QString EmitContext::real(const QString &id)
{
    const std::optional<double> value = literal(id);
    return value ? withPoint(*value) : number(id);
}

QString EmitContext::vec3(const QString &id)
{
    if (wired(id)) {
        if (wires.value(id).first().type != SocketType::Number)
            return wire(id);
        use(Helper::Vec);
        return QStringLiteral("vec(") + wire(id) + QLatin1Char(')');
    }
    const QVariantList value = inputValue(*node, input(id)).toList();
    QStringList parts;
    for (int i = 0; i < 3; ++i) {
        const QString component = QStringLiteral("xyz").sliced(i, 1);
        const QString whole = exposedKeys.value(id);
        const QString one = exposedKeys.value(id + QLatin1Char('.') + component);
        if (!whole.isEmpty())
            parts.append(param(whole + QLatin1Char('_') + component));
        else if (!one.isEmpty())
            parts.append(param(one));
        else
            parts.append(formatNumber(value.at(i).toDouble()));
    }
    return luaVector(parts.at(0), parts.at(1), parts.at(2));
}

QString EmitContext::color(const QString &id)
{
    if (wired(id)) {
        if (wires.value(id).first().type != SocketType::Number)
            return wire(id);
        use(Helper::Vec);
        return QStringLiteral("vec(") + wire(id) + QLatin1Char(')');
    }
    if (exposedKeys.contains(id))
        return param(exposedKeys.value(id));
    const std::array<double, 3> c = rgb(inputValue(*node, input(id)).toString());
    return luaVector(channel(c[0]), channel(c[1]), channel(c[2]));
}

QString EmitContext::boolean(const QString &id) const
{
    if (wired(id))
        return wire(id);
    if (exposedKeys.contains(id))
        return param(exposedKeys.value(id));
    return inputValue(*node, input(id)).toBool() ? QStringLiteral("true") : QStringLiteral("false");
}

QString EmitContext::wire(const QString &id) const
{
    const QList<EmitWire> all = wires.value(id);
    return all.isEmpty() ? QString() : all.first().lua;
}

QStringList EmitContext::list(const QString &id) const
{
    QStringList out;
    for (const EmitWire &w : wires.value(id))
        out.append(w.lua);
    return out;
}

QString EmitContext::geometry(const QString &id)
{
    if (!wired(id) && input(id).required) {
        warn(id, QStringLiteral("unconnected"),
             QCoreApplication::translate("SceneGraph", "Nothing is connected to \"%1\", so this node gives nothing").arg(id));
    }
    return wire(id);
}

QVariant EmitContext::option(const QString &id) const
{
    return optionValue(*node, id);
}

QString EmitContext::target(const QString &output) const
{
    return luaOutput(*node, outputs, output);
}

void EmitContext::use(Helper helper)
{
    for (const Helper needed : helperDef(helper).needs)
        use(needed);
    helpers.insert(int(helper));
}

void EmitContext::warn(const QString &inputId, const QString &code, const QString &message)
{
    warnings.append({node->id, inputId, code, message});
}

// --- values -------------------------------------------------------------------------------------------

void emitNumber(EmitContext &c)
{
    c.assign(c.real(text("value")));
}

void emitVector(EmitContext &c)
{
    c.assign(luaVector(c.number(text("x")), c.number(text("y")), c.number(text("z"))));
}

void emitSplit(EmitContext &c)
{
    const QString vector = c.vec3(text("vector"));
    // A literal vector holds integers.
    c.add(QStringLiteral("do"));
    c.add(QStringLiteral("  local a = ") + vector);
    int index = 0;
    for (const char *component : {"x", "y", "z"})
        c.add(QStringLiteral("  %1 = a[%2] + 0.0").arg(c.target(text(component))).arg(++index));
    c.add(QStringLiteral("end"));
}

void emitColor(EmitContext &c)
{
    c.assign(c.color(text("color")));
}

void emitTime(EmitContext &c)
{
    c.assign(QStringLiteral("time * ") + c.number(text("speed")) + QStringLiteral(" + ") + c.number(text("offset")));
}

void emitMath(EmitContext &c)
{
    const QString op = c.option(text("op")).toString();
    const QString a = c.real(text("a"));
    const QString b = c.real(text("b"));
    const auto infix = [&](const char *sign) { return a + QLatin1Char(' ') + QLatin1String(sign) + QLatin1Char(' ') + b; };
    // By zero gives 0: % would be an error, and / infinity.
    const auto divided = [&](const char *sign) {
        if (const std::optional<double> divisor = c.literal(text("b")))
            return *divisor == 0.0 ? QStringLiteral("0.0") : infix(sign);
        return b + QStringLiteral(" == 0 and 0.0 or ") + infix(sign);
    };
    if (op == QLatin1String("add"))
        c.assign(infix("+"));
    else if (op == QLatin1String("subtract"))
        c.assign(infix("-"));
    else if (op == QLatin1String("multiply"))
        c.assign(infix("*"));
    else if (op == QLatin1String("divide"))
        c.assign(divided("/"));
    else if (op == QLatin1String("modulo"))
        c.assign(divided("%"));
    else if (op == QLatin1String("power"))
        c.assign(infix("^"));
    else if (op == QLatin1String("min") || op == QLatin1String("max"))
        c.assign(QStringLiteral("math.") + op + QLatin1Char('(') + a + QStringLiteral(", ") + b + QLatin1Char(')'));
    else if (op == QLatin1String("sine"))
        c.assign(QStringLiteral("math.sin(math.rad(") + a + QStringLiteral("))"));
    else if (op == QLatin1String("cosine"))
        c.assign(QStringLiteral("math.cos(math.rad(") + a + QStringLiteral("))"));
    else if (op == QLatin1String("absolute"))
        c.assign(QStringLiteral("math.abs(") + a + QLatin1Char(')'));
    else
        c.assign(a + QStringLiteral(" // 1.0")); // math.floor would give an integer
}

void emitNoise(EmitContext &c)
{
    c.use(Helper::Sampled);
    const bool simplex = c.option(text("kind")).toString() == QLatin1String("simplex");
    QString call = (simplex ? QStringLiteral("sampled(noise.simplex, ") : QStringLiteral("sampled(noise.fbm, "))
                   + c.vec3(text("position")) + QStringLiteral(", ") + c.number(text("frequency"));
    if (!simplex)
        call += QStringLiteral(", ") + c.number(text("octaves"));
    c.assign(call + QStringLiteral(") * ") + c.number(text("amplitude")));
}

void emitRemap(EmitContext &c)
{
    c.use(Helper::Remap);
    c.assign(QStringLiteral("remap(") + c.real(text("value")) + QStringLiteral(", ") + c.real(text("from_min")) + QStringLiteral(", ")
             + c.real(text("from_max")) + QStringLiteral(", ") + c.real(text("to_min")) + QStringLiteral(", ") + c.real(text("to_max"))
             + (c.option(text("clamp")).toBool() ? QStringLiteral(", true)") : QStringLiteral(", false)")));
}

// --- geometry -------------------------------------------------------------------------------------------

namespace {

QString numbers(EmitContext &c, std::initializer_list<const char *> ids)
{
    QStringList out;
    for (const char *id : ids)
        out.append(c.number(text(id)));
    return out.join(QStringLiteral(", "));
}

void assignPart(EmitContext &c, const QString &mesh)
{
    c.use(Helper::Part);
    c.assign(QStringLiteral("part(\"") + c.id() + QStringLiteral("\", ") + mesh + QLatin1Char(')'));
}

// v.id = each("id", source, function(a) ... return a end), or nothing to draw without a source.
void assignEach(EmitContext &c, const QString &source, const QStringList &body, const QString &result = QStringLiteral("a"))
{
    if (source.isEmpty()) {
        c.assign(QStringLiteral("{}"));
        return;
    }
    c.use(Helper::Each);
    c.assign(QStringLiteral("each(\"") + c.id() + QStringLiteral("\", ") + source + QStringLiteral(", function(a)"));
    for (const QString &line : body)
        c.add(QStringLiteral("  ") + line);
    c.add(QStringLiteral("  return ") + result);
    c.add(QStringLiteral("end)"));
}

} // namespace

void emitPlane(EmitContext &c)
{
    assignPart(c, QStringLiteral("geo.grid(") + numbers(c, {"width", "height", "columns", "rows"}) + QLatin1Char(')'));
}

void emitBox(EmitContext &c)
{
    assignPart(c, QStringLiteral("geo.box(") + numbers(c, {"width", "height", "depth"}) + QLatin1Char(')'));
}

void emitSphere(EmitContext &c)
{
    assignPart(c, QStringLiteral("geo.sphere(") + numbers(c, {"radius", "segments", "rings"}) + QLatin1Char(')'));
}

void emitCylinder(EmitContext &c)
{
    assignPart(c, QStringLiteral("geo.cylinder(") + numbers(c, {"radius", "height", "segments"}) + QLatin1Char(')'));
}

void emitTorus(EmitContext &c)
{
    assignPart(c, QStringLiteral("geo.torus(") + numbers(c, {"radius", "thickness", "segments", "sides"}) + QLatin1Char(')'));
}

void emitLine(EmitContext &c)
{
    const QString points = c.wire(text("points"));
    if (points.isEmpty()) {
        assignPart(c, QStringLiteral("geo.line({") + c.vec3(text("start")) + QStringLiteral(", ") + c.vec3(text("end")) + QStringLiteral("})"));
        return;
    }
    // A node with nothing connected gives no points, which geo.line refuses.
    c.use(Helper::Part);
    c.assign(QStringLiteral("#%1 > 1 and part(\"%2\", geo.line(%1)) or {}").arg(points, c.id()));
}

void emitModel(EmitContext &c)
{
    const QString file = c.option(text("file")).toString();
    if (file.isEmpty()) {
        c.warn(text("file"), QStringLiteral("unconnected"), QCoreApplication::translate("SceneGraph", "No model file is chosen"));
        c.assign(QStringLiteral("{}"));
        return;
    }
    c.use(Helper::Model);
    c.assign(QStringLiteral("model(\"") + c.id() + QStringLiteral("\", ") + luaString(file) + QStringLiteral(", ") + c.number(text("size"))
             + QLatin1Char(')'));
}

void emitPointGrid(EmitContext &c)
{
    const auto cells = [&](const char *id) {
        const std::optional<double> count = c.literal(text(id));
        return count ? formatNumber(*count - 1) : c.number(text(id)) + QStringLiteral(" - 1");
    };
    const QString size = numbers(c, {"width", "height"});
    c.assign(QStringLiteral("geo.grid(") + size + QStringLiteral(", ") + cells("columns") + QStringLiteral(", ") + cells("rows")
             + QStringLiteral("):get(\"position\")"));
}

void emitPointsFrom(EmitContext &c)
{
    const QString source = c.geometry(text("geometry"));
    c.use(Helper::Positions);
    c.assign(QStringLiteral("positions(") + (source.isEmpty() ? QStringLiteral("{}") : source) + QLatin1Char(')'));
}

void emitPointsShow(EmitContext &c)
{
    const QString points = c.geometry(text("points"));
    if (points.isEmpty()) {
        c.assign(QStringLiteral("{}"));
        return;
    }
    c.use(Helper::Part);
    c.assign(QStringLiteral("#%1 > 0 and part(\"%2\", geo.points(%1)) or {}").arg(points, c.id()));
}

void emitTransform(EmitContext &c)
{
    const QString source = c.geometry(text("geometry"));
    if (source.isEmpty()) {
        assignEach(c, source, {});
        return;
    }
    c.use(Helper::Placed);
    c.use(Helper::Move);
    assignEach(c, source, {},
               QStringLiteral("move(a, placed(") + c.vec3(text("translate")) + QStringLiteral(", ") + c.vec3(text("rotate"))
                   + QStringLiteral(", ") + c.vec3(text("scale")) + QStringLiteral("))"));
}

void emitDisplace(EmitContext &c)
{
    const QString source = c.geometry(text("geometry"));
    if (source.isEmpty()) {
        assignEach(c, source, {});
        return;
    }
    c.use(Helper::Baked);
    c.use(Helper::Smooth);
    const QString kind = c.option(text("kind")).toString();
    QString spec = QStringLiteral("{freq = 1 / ") + c.bounded(text("size"));
    if (kind != QLatin1String("simplex"))
        spec += QStringLiteral(", octaves = ") + c.number(text("octaves"));
    spec += QStringLiteral(", offset = ") + c.vec3(text("offset")) + QStringLiteral(", kind = ") + luaString(kind) + QLatin1Char('}');
    assignEach(c, source,
               {QStringLiteral("a.mesh = baked(a)"),
                QStringLiteral("a.mesh:displace(") + spec + QStringLiteral(", ") + c.number(text("amount")) + QLatin1Char(')'),
                QStringLiteral("smooth(a.mesh)")});
}

void emitNormals(EmitContext &c)
{
    const QString source = c.geometry(text("geometry"));
    if (!source.isEmpty()) {
        c.use(Helper::Baked);
        c.use(Helper::Smooth);
    }
    assignEach(c, source, {QStringLiteral("a.mesh = baked(a)"), QStringLiteral("smooth(a.mesh)")});
}

void emitMerge(EmitContext &c)
{
    c.geometry(text("geometry")); // for the warning
    const QStringList sources = c.list(text("geometry"));
    if (sources.isEmpty()) {
        assignEach(c, {}, {});
        return;
    }
    c.use(Helper::Join);
    // The parts only gain this node in their trace, so that selecting it highlights them.
    assignEach(c, QStringLiteral("join(") + sources.join(QStringLiteral(", ")) + QLatin1Char(')'), {});
}

void emitSetMaterial(EmitContext &c)
{
    const QString source = c.geometry(text("geometry"));
    const QString material = c.wire(text("material"));
    QStringList body;
    if (!material.isEmpty()) {
        body.append((c.option(text("only_unassigned")).toBool() ? QStringLiteral("a.material = a.material or ") : QStringLiteral("a.material = "))
                    + material);
    }
    assignEach(c, source, body);
}

// --- materials ------------------------------------------------------------------------------------------

namespace {

// {name = "...", clear = ..., uniforms = {...}} with the values that differ from the defaults of
// `name`, in the order of ProceduralMaterials.
void assignMaterial(EmitContext &c, const char *material, const QString &name, const QStringList &textures = {})
{
    QStringList uniforms;
    for (const ProceduralMaterialParam &p : proceduralMaterial(material)->params) {
        const QString id = text(p.name);
        if (std::none_of(c.inputs.begin(), c.inputs.end(), [&](const SocketDef &s) { return s.id == id; }))
            continue;
        QString value;
        if (id == QLatin1String("emissive")) {
            const QString strength = text("emission");
            if (c.untouched(id) && c.untouched(strength))
                continue;
            const std::optional<double> n = c.literal(strength);
            if (n && !c.wired(id) && !c.exposedKeys.contains(id)) {
                const std::array<double, 3> rgbValue = rgb(inputValue(*c.node, c.input(id)).toString());
                value = luaVector(channel(rgbValue[0] * *n), channel(rgbValue[1] * *n), channel(rgbValue[2] * *n));
            } else if (n == 1.0) {
                value = c.color(id);
            } else {
                c.use(Helper::Scaled);
                value = QStringLiteral("scaled(") + c.color(id) + QStringLiteral(", ") + c.number(strength) + QLatin1Char(')');
            }
        } else if (id == QLatin1String("fill")) {
            const QString opacity = text("fill_opacity");
            if (c.untouched(id) && c.untouched(opacity))
                continue;
            c.use(Helper::Faded);
            value = QStringLiteral("faded(") + c.color(id) + QStringLiteral(", ") + c.number(opacity) + QLatin1Char(')');
        } else {
            if (c.untouched(id))
                continue;
            value = p.components == 1 ? c.number(id) : c.color(id);
        }
        uniforms.append(id + QStringLiteral(" = ") + value);
    }
    uniforms += textures;

    // See-through parts are drawn last. Between the edges of a wireframe there is always a gap.
    QString clear;
    const QString opacity = text("opacity");
    if (text(material) == QLatin1String("drift.wireframe"))
        clear = QStringLiteral("clear = true, ");
    else if (const std::optional<double> value = c.literal(opacity))
        clear = *value < 1.0 ? QStringLiteral("clear = true, ") : QString();
    else
        clear = QStringLiteral("clear = ") + c.number(opacity) + QStringLiteral(" < 1, ");
    c.assign(QStringLiteral("{name = ") + luaString(name) + QStringLiteral(", ") + clear + QStringLiteral("uniforms = {")
             + uniforms.join(QStringLiteral(", ")) + QStringLiteral("}}"));
}

} // namespace

void emitPbr(EmitContext &c)
{
    const QString preset = c.option(text("preset")).toString();
    assignMaterial(c, "drift.pbr", preset == QLatin1String("none") ? text("drift.pbr") : preset);
}

void emitMatcap(EmitContext &c)
{
    const QString image = c.option(text("image")).toString();
    assignMaterial(c, "drift.matcap", text("drift.matcap"),
                   image.isEmpty() ? QStringList() : QStringList{QStringLiteral("matcap = ") + luaString(image)});
}

void emitToon(EmitContext &c)
{
    assignMaterial(c, "drift.toon", text("drift.toon"));
}

void emitUnlit(EmitContext &c)
{
    assignMaterial(c, "drift.unlit", text("drift.unlit"));
}

void emitWireframe(EmitContext &c)
{
    assignMaterial(c, "drift.wireframe", text("drift.wireframe"));
}

// --- scene ------------------------------------------------------------------------------------------------

namespace {

QString shadowTable(EmitContext &c)
{
    const QString size = QStringLiteral("{size = ") + formatNumber(c.option(text("shadow_size")).toDouble()) + QLatin1Char('}');
    const QString on = c.boolean(text("shadow"));
    if (on == QLatin1String("true"))
        return size;
    return on == QLatin1String("false") ? on : on + QStringLiteral(" and ") + size;
}

} // namespace

// Positions stay relative to the centre of the canvas; the Output adds it.
void emitPointLight(EmitContext &c)
{
    c.assign(QStringLiteral("{type = \"point\", pos = ") + c.vec3(text("position")) + QStringLiteral(", color = ") + c.color(text("color"))
             + QStringLiteral(", intensity = ") + c.number(text("intensity")) + QStringLiteral(", range = ") + c.number(text("range"))
             + QLatin1Char('}'));
}

void emitDirectionalLight(EmitContext &c)
{
    c.assign(QStringLiteral("{type = \"directional\", dir = ") + c.vec3(text("direction")) + QStringLiteral(", color = ") + c.color(text("color"))
             + QStringLiteral(", intensity = ") + c.number(text("intensity")) + QStringLiteral(", shadow = ") + shadowTable(c)
             + QLatin1Char('}'));
}

void emitSpotLight(EmitContext &c)
{
    c.use(Helper::Toward);
    const QString position = c.vec3(text("position"));
    // scene:light takes the half angle.
    c.assign(QStringLiteral("{type = \"spot\", pos = ") + position + QStringLiteral(", dir = toward(") + position + QStringLiteral(", ")
             + c.vec3(text("target")) + QStringLiteral("), color = ") + c.color(text("color")) + QStringLiteral(", intensity = ")
             + c.number(text("intensity")) + QStringLiteral(", range = ") + c.number(text("range")) + QStringLiteral(", cone = math.rad(")
             + c.bounded(text("angle")) + QStringLiteral(" / 2), shadow = ") + shadowTable(c) + QLatin1Char('}'));
}

void emitEnvironment(EmitContext &c)
{
    c.assign(QStringLiteral("{rig = ") + luaString(c.option(text("rig")).toString()) + QStringLiteral(", intensity = ")
             + c.bounded(text("intensity")) + QLatin1Char('}'));
}

void emitCamera(EmitContext &c)
{
    const QString eye = c.vec3(text("position"));
    const QString target = c.vec3(text("target"));
    QString up;
    if (c.literal(text("roll")) != 0.0) {
        c.use(Helper::Rolled);
        up = QStringLiteral("up = rolled(") + eye + QStringLiteral(", ") + target + QStringLiteral(", ") + c.number(text("roll"))
             + QStringLiteral("), ");
    }
    c.assign(QStringLiteral("{eye = ") + eye + QStringLiteral(", target = ") + target + QStringLiteral(", ") + up
             + QStringLiteral("fov = math.rad(") + c.bounded(text("fov")) + QStringLiteral(")}"));
}

QString scriptHeader(const QList<SocketDef> &inputs)
{
    QStringList names;
    for (const SocketDef &s : inputs)
        names.append(s.id);
    return QStringLiteral("(function(") + names.join(QStringLiteral(", ")) + QLatin1Char(')');
}

void emitScript(EmitContext &c)
{
    QStringList targets;
    for (const SocketDef &s : std::as_const(c.outputs))
        targets.append(c.target(s.id));

    // The code may write to whatever it is given, so nothing it gets is shared with another node.
    const auto own = [&](const QString &x) {
        c.use(Helper::Copied);
        return QStringLiteral("copied(") + x + QLatin1Char(')');
    };
    QStringList arguments;
    for (const SocketDef &s : std::as_const(c.inputs)) {
        const QString source = c.wire(s.id);
        switch (s.type) {
        case SocketType::Geometry:
            if (source.isEmpty()) {
                arguments.append(QStringLiteral("{}"));
            } else {
                c.use(Helper::Unshared);
                arguments.append(QStringLiteral("unshared(\"") + c.id() + QStringLiteral("\", ") + source + QLatin1Char(')'));
            }
            break;
        case SocketType::Points:
            arguments.append(source.isEmpty() ? QStringLiteral("nil") : source + QStringLiteral(":slice()"));
            break;
        case SocketType::Number: arguments.append(c.number(s.id)); break;
        case SocketType::Bool: arguments.append(c.boolean(s.id)); break;
        case SocketType::Vec3: arguments.append(source.isEmpty() ? c.vec3(s.id) : own(c.vec3(s.id))); break;
        case SocketType::Color:
            arguments.append(source.isEmpty() && !c.exposedKeys.contains(s.id) ? c.color(s.id) : own(c.color(s.id)));
            break;
        default: arguments.append(source.isEmpty() ? QStringLiteral("nil") : own(source)); break;
        }
    }

    c.add(targets.join(QStringLiteral(", ")) + QStringLiteral(" = ") + scriptHeader(c.inputs));
    c.codeLine = int(c.lines.size());
    const QString code = c.option(text("code")).toString();
    // Lua reads the line feed above and a leading carriage return as one line break.
    c.add(code.startsWith(QLatin1Char('\r')) ? QLatin1Char(' ') + code : code);
    c.add(QStringLiteral("end)(") + arguments.join(QStringLiteral(", ")) + QLatin1Char(')'));
    for (const SocketDef &s : std::as_const(c.outputs)) {
        const QString target = c.target(s.id);
        if (s.type == SocketType::Geometry) {
            c.use(Helper::AsGeometry);
            c.add(target + QStringLiteral(" = as_geometry(\"") + c.id() + QStringLiteral("\", ") + target + QLatin1Char(')'));
        } else {
            c.use(Helper::AsValue);
            c.add(target + QStringLiteral(" = as_value(\"") + s.id + QStringLiteral("\", \"") + socketTypeName(s.type) + QStringLiteral("\", ")
                  + target + QLatin1Char(')'));
        }
    }
}

void emitOutput(EmitContext &c)
{
    c.add(QStringLiteral("scene:output{linear = true, tonemap = ") + luaString(c.option(text("tonemap")).toString())
          + QStringLiteral(", exposure = ") + c.bounded(text("exposure")) + QLatin1Char('}'));
    if (c.wired(text("camera"))) {
        c.use(Helper::Centred);
        c.add(QStringLiteral("scene:camera(centred(") + c.wire(text("camera")) + QStringLiteral(", \"eye\", \"target\"))"));
        c.warn(text("camera"), QStringLiteral("own_camera"),
               QCoreApplication::translate("SceneGraph", "With its own camera the clip is a flat layer: it shares no depth with other 3D clips"));
    }
    if (c.wired(text("environment")))
        c.add(QStringLiteral("scene:environment(") + c.wire(text("environment")) + QLatin1Char(')'));
    const QList<EmitWire> lights = c.wires.value(text("light"));
    for (const EmitWire &light : lights) {
        // A Script's light may have a position too.
        if (light.nodeType == QLatin1String("light_directional")) {
            c.add(QStringLiteral("scene:light(") + light.lua + QLatin1Char(')'));
        } else {
            c.use(Helper::Centred);
            c.add(QStringLiteral("scene:light(centred(") + light.lua + QStringLiteral(", \"pos\"))"));
        }
    }
    if (lights.size() > 8) {
        c.warn(text("light"), QStringLiteral("lights"),
               QCoreApplication::translate("SceneGraph", "%1 lights are connected, and only the first 8 shine").arg(lights.size()));
    }
    const QStringList parts = c.list(text("geometry"));
    if (parts.isEmpty())
        return;
    c.use(Helper::Draw);
    if (parts.size() > 1)
        c.use(Helper::Join);
    c.add(parts.size() > 1 ? QStringLiteral("draw(join(") + parts.join(QStringLiteral(", ")) + QStringLiteral("))")
                           : QStringLiteral("draw(") + parts.first() + QLatin1Char(')'));
}

} // namespace drift::scenegraph
