#include "app/scenegraph/SceneRegistry.h"

#include "app/scenegraph/SceneEmit.h"
#include "engine/procedural/ProceduralAssetSet.h"
#include "engine/procedural/ProceduralMaterials.h"

#include <QCoreApplication>
#include <QHash>
#include <QSet>

#include <algorithm>
#include <array>
#include <cmath>

namespace drift::scenegraph {

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

QString english(const char *text)
{
    return QString::fromUtf8(text);
}

struct Range
{
    double min;
    double max;
};

struct Number
{
    double def;
    Range soft;
    double step;
    Range hard{-kInf, kInf};
    const char *unit = "";
};

SocketDef socket(const char *id, const char *label, SocketType type)
{
    SocketDef s;
    s.id = QString::fromLatin1(id);
    s.label = english(label);
    s.type = type;
    return s;
}

SocketDef number(const char *id, const char *label, const Number &n)
{
    SocketDef s = socket(id, label, SocketType::Number);
    s.def = n.def;
    s.softMin = n.soft.min;
    s.softMax = n.soft.max;
    s.step = n.step;
    s.min = n.hard.min;
    s.max = n.hard.max;
    s.unit = QString::fromUtf8(n.unit);
    return s;
}

SocketDef integer(const char *id, const char *label, int def, int min, int max)
{
    SocketDef s = number(id, label, {double(def), {double(min), double(max)}, 1.0, {double(min), double(max)}});
    s.integer = true;
    return s;
}

SocketDef vec3(const char *id, const char *label, const std::array<double, 3> &def, Range soft, double step,
               const char *unit = "")
{
    SocketDef s = number(id, label, {0.0, soft, step, {-kInf, kInf}, unit});
    s.type = SocketType::Vec3;
    s.def = QVariantList{def[0], def[1], def[2]};
    return s;
}

SocketDef color(const char *id, const char *label, const QString &def)
{
    SocketDef s = socket(id, label, SocketType::Color);
    s.def = def;
    return s;
}

SocketDef boolean(const char *id, const char *label, bool def)
{
    SocketDef s = socket(id, label, SocketType::Bool);
    s.def = def;
    return s;
}

SocketDef required(SocketDef s)
{
    s.required = true;
    return s;
}

SocketDef list(SocketDef s)
{
    s.list = true;
    return s;
}

OptionDef choice(const char *id, const char *label, const QVariant &def, const QList<OptionChoice> &choices)
{
    return {QString::fromLatin1(id), english(label), OptionKind::Choice, def, choices};
}

OptionDef option(const char *id, const char *label, OptionKind kind, const QVariant &def)
{
    return {QString::fromLatin1(id), english(label), kind, def, {}};
}

OptionDef numberOption(const char *id, const char *label, double def, double min, double max, double step)
{
    return {QString::fromLatin1(id), english(label), OptionKind::Number, def, {}, min, max, step};
}

// A choice of whole numbers, each its own label.
OptionDef countChoice(const char *id, const char *label, int def, int from, int to, int step)
{
    OptionDef o = choice(id, label, double(def), {});
    for (int n = from; n <= to; n += step)
        o.choices.append({double(n), QString::number(n)});
    return o;
}

OptionChoice item(const char *value, const char *label)
{
    return {QString::fromLatin1(value), english(label)};
}

QString white()
{
    return QStringLiteral("#ffffff");
}

SocketDef geometryIn()
{
    return required(socket("geometry", QT_TRANSLATE_NOOP("SceneGraph", "Geometry"), SocketType::Geometry));
}

SocketDef geometryOut()
{
    return socket("geometry", QT_TRANSLATE_NOOP("SceneGraph", "Geometry"), SocketType::Geometry);
}

SocketDef pointsOut()
{
    return socket("points", QT_TRANSLATE_NOOP("SceneGraph", "Points"), SocketType::Points);
}

SocketDef pixels(const char *id, const char *label, double def, double softMax)
{
    return number(id, label, {def, {0.0, softMax}, 1.0, {-kInf, kInf}, "px"});
}

SocketDef position(const char *id, const char *label, const std::array<double, 3> &def)
{
    return vec3(id, label, def, {-2000.0, 2000.0}, 1.0, "px");
}

// Cells along each axis: a deformer only moves vertices that are there.
SocketDef cells(const char *id, const char *label)
{
    SocketDef s = vec3(id, label, {1.0, 1.0, 1.0}, {1.0, 100.0}, 1.0);
    s.min = 1.0;
    s.max = 1000.0;
    s.integer = true;
    return s;
}

// The evaluation clamps what a wire or a parameter brings to what the device draws.
SocketDef cloneCount(const char *id, const char *label, int def, int softMax)
{
    SocketDef s = integer(id, label, def, 1, 100000);
    s.softMax = softMax;
    return s;
}

SocketDef angle(const char *id, const char *label, double def)
{
    return number(id, label, {def, {-360.0, 360.0}, 1.0, {-kInf, kInf}, "°"});
}

SocketDef seedIn()
{
    SocketDef s = integer("seed", QT_TRANSLATE_NOOP("SceneGraph", "Seed"), 0, 0, 1000000);
    s.softMax = 100.0;
    return s;
}

SocketDef clonesSocket()
{
    return socket("clones", QT_TRANSLATE_NOOP("SceneGraph", "Clones"), SocketType::Clones);
}

OptionDef alignOption(const char *label)
{
    return option("align", label, OptionKind::Toggle, true);
}

OptionDef noiseKind()
{
    return choice("kind", QT_TRANSLATE_NOOP("SceneGraph", "Kind"), QStringLiteral("perlin"),
                  {item("perlin", QT_TRANSLATE_NOOP("SceneGraph", "Perlin")),
                   item("simplex", QT_TRANSLATE_NOOP("SceneGraph", "Simplex"))});
}

OptionDef shadowSize()
{
    OptionDef o = choice("shadow_size", QT_TRANSLATE_NOOP("SceneGraph", "Shadow resolution"), 2048.0, {});
    for (const int size : {512, 1024, 2048, 4096})
        o.choices.append({double(size), QString::number(size)});
    return o;
}

// --- materials ----------------------------------------------------------------------------------

// Labels and ranges, which ProceduralMaterials.h has not. A parameter without a row here gets no
// socket, and tst_scenedoc fails.
struct MaterialInput
{
    const char *param;
    const char *label;
    Number number{0.0, {0.0, 1.0}, 0.01};
    bool integer = false;
};

const QList<MaterialInput> &materialInputs()
{
    static const QList<MaterialInput> rows{
        {"drift.pbr.baseColor", QT_TRANSLATE_NOOP("SceneGraph", "Color")},
        {"drift.pbr.metallic", QT_TRANSLATE_NOOP("SceneGraph", "Metallic"), {0.0, {0.0, 1.0}, 0.01, {0.0, 1.0}}},
        {"drift.pbr.roughness", QT_TRANSLATE_NOOP("SceneGraph", "Roughness"), {0.0, {0.0, 1.0}, 0.01, {0.0, 1.0}}},
        {"drift.pbr.ior", QT_TRANSLATE_NOOP("SceneGraph", "Index of refraction"), {0.0, {1.0, 2.5}, 0.01, {1.0, 5.0}}},
        {"drift.pbr.emissive", QT_TRANSLATE_NOOP("SceneGraph", "Glow color")},
        {"drift.pbr.opacity", QT_TRANSLATE_NOOP("SceneGraph", "Opacity"), {0.0, {0.0, 1.0}, 0.01, {0.0, 1.0}}},
        {"drift.matcap.baseColor", QT_TRANSLATE_NOOP("SceneGraph", "Color")},
        {"drift.matcap.opacity", QT_TRANSLATE_NOOP("SceneGraph", "Opacity"), {0.0, {0.0, 1.0}, 0.01, {0.0, 1.0}}},
        {"drift.toon.baseColor", QT_TRANSLATE_NOOP("SceneGraph", "Color")},
        {"drift.toon.bands", QT_TRANSLATE_NOOP("SceneGraph", "Tones"), {0.0, {1.0, 8.0}, 1.0, {1.0, 8.0}}, true},
        {"drift.toon.shade", QT_TRANSLATE_NOOP("SceneGraph", "Darkest tone"), {0.0, {0.0, 1.0}, 0.01, {0.0, 1.0}}},
        {"drift.toon.highlight", QT_TRANSLATE_NOOP("SceneGraph", "Highlight"), {0.0, {0.0, 1.0}, 0.01, {0.0, 1.0}}},
        {"drift.toon.opacity", QT_TRANSLATE_NOOP("SceneGraph", "Opacity"), {0.0, {0.0, 1.0}, 0.01, {0.0, 1.0}}},
        {"drift.unlit.baseColor", QT_TRANSLATE_NOOP("SceneGraph", "Color")},
        {"drift.unlit.opacity", QT_TRANSLATE_NOOP("SceneGraph", "Opacity"), {0.0, {0.0, 1.0}, 0.01, {0.0, 1.0}}},
        {"drift.wireframe.baseColor", QT_TRANSLATE_NOOP("SceneGraph", "Line color")},
        {"drift.wireframe.width", QT_TRANSLATE_NOOP("SceneGraph", "Line width"), {0.0, {0.0, 10.0}, 0.1, {0.0, kInf}, "px"}},
        {"drift.wireframe.fill", QT_TRANSLATE_NOOP("SceneGraph", "Fill color")},
        {"drift.wireframe.opacity", QT_TRANSLATE_NOOP("SceneGraph", "Opacity"), {0.0, {0.0, 1.0}, 0.01, {0.0, 1.0}}},
    };
    return rows;
}

// As a number of few digits: 0.3f is 0.30000001192092896 as a double.
double fromFloat(float value)
{
    return std::round(double(value) * 1e6) / 1e6;
}

QString hexColor(const float *rgb, double scale)
{
    QString out = QStringLiteral("#");
    for (int i = 0; i < 3; ++i)
        out += QStringLiteral("%1").arg(qBound(0, qRound(double(rgb[i]) / scale * 255.0), 255), 2, 16, QLatin1Char('0'));
    return out;
}

// The socket defaults for a material parameter holding `value`. A colour input stops at 1, so the
// rest of a brighter emissive goes into `emission`.
void setMaterialDefault(QList<SocketDef> &sockets, const ProceduralMaterialParam &param, const float *value)
{
    const auto set = [&](const QString &id, const QVariant &def) {
        for (SocketDef &s : sockets)
            if (s.id == id)
                s.def = def;
    };
    const QString id = QString::fromLatin1(param.name);
    if (param.components == 1) {
        set(id, fromFloat(value[0]));
        return;
    }
    const bool emissive = id == QLatin1String("emissive");
    const double scale = emissive ? std::max(1.0, fromFloat(*std::max_element(value, value + 3))) : 1.0;
    set(id, hexColor(value, scale));
    if (emissive)
        set(QStringLiteral("emission"), scale);
    if (id == QLatin1String("fill"))
        set(QStringLiteral("fill_opacity"), fromFloat(value[3]));
}

QList<SocketDef> materialSockets(const char *name)
{
    QList<SocketDef> out;
    const ProceduralMaterial *material = proceduralMaterial(name);
    for (const ProceduralMaterialParam &param : material->params) {
        const std::string key = std::string(name) + '.' + param.name;
        const auto row = std::find_if(materialInputs().begin(), materialInputs().end(),
                                      [&](const MaterialInput &m) { return key == m.param; });
        if (row == materialInputs().end())
            continue;
        if (param.components == 1) {
            SocketDef s = number(param.name, row->label, row->number);
            s.integer = row->integer;
            out.append(s);
        } else {
            out.append(color(param.name, row->label, white()));
        }
        if (QLatin1String(param.name) == QLatin1String("emissive"))
            out.append(number("emission", QT_TRANSLATE_NOOP("SceneGraph", "Glow strength"), {1.0, {0.0, 10.0}, 0.1, {0.0, kInf}}));
        if (QLatin1String(param.name) == QLatin1String("fill"))
            out.append(number("fill_opacity", QT_TRANSLATE_NOOP("SceneGraph", "Fill opacity"), {0.0, {0.0, 1.0}, 0.01, {0.0, 1.0}}));
        setMaterialDefault(out, param, param.value.data());
    }
    return out;
}

NodeDef materialNode(const char *type, const char *label, const char *material, const char *description,
                     const QStringList &keywords, const QList<OptionDef> &options, void (*emitLua)(EmitContext &))
{
    return {QString::fromLatin1(type), english(label), QStringLiteral("materials"), english(description),
            QStringLiteral("violet"), keywords, materialSockets(material),
            {socket("material", QT_TRANSLATE_NOOP("SceneGraph", "Material"), SocketType::Material)}, options, emitLua};
}

OptionDef presetOption()
{
    static const QHash<QString, QString> labels{
        {QStringLiteral("drift.plastic"), english(QT_TRANSLATE_NOOP("SceneGraph", "Plastic"))},
        {QStringLiteral("drift.clay"), english(QT_TRANSLATE_NOOP("SceneGraph", "Clay"))},
        {QStringLiteral("drift.brushedMetal"), english(QT_TRANSLATE_NOOP("SceneGraph", "Brushed metal"))},
        {QStringLiteral("drift.chrome"), english(QT_TRANSLATE_NOOP("SceneGraph", "Chrome"))},
        {QStringLiteral("drift.gold"), english(QT_TRANSLATE_NOOP("SceneGraph", "Gold"))},
        {QStringLiteral("drift.glass"), english(QT_TRANSLATE_NOOP("SceneGraph", "Glass"))},
        {QStringLiteral("drift.neon"), english(QT_TRANSLATE_NOOP("SceneGraph", "Neon"))},
    };
    OptionDef o = choice("preset", QT_TRANSLATE_NOOP("SceneGraph", "Preset"), QStringLiteral("none"),
                         {item("none", QT_TRANSLATE_NOOP("SceneGraph", "None"))});
    for (const ProceduralMaterialPreset &preset : proceduralMaterialPresets()) {
        if (std::string_view(preset.material) != "drift.pbr")
            continue;
        const QString name = QString::fromLatin1(preset.name);
        o.choices.append({name, labels.value(name, name.sliced(qsizetype(kBuiltinShaderPrefix.size())))});
    }
    return o;
}

// The PBR sockets with the defaults of a preset.
const QList<SocketDef> &presetSockets(const QString &preset)
{
    static const QHash<QString, QList<SocketDef>> all = [] {
        QHash<QString, QList<SocketDef>> out;
        for (const ProceduralMaterialPreset &p : proceduralMaterialPresets()) {
            QList<SocketDef> sockets = materialSockets(p.material);
            for (const auto &[name, values] : p.values)
                setMaterialDefault(sockets, *proceduralMaterial(p.material)->param(name), values.data());
            out.insert(QString::fromLatin1(p.name), sockets);
        }
        out.insert(QStringLiteral("none"), materialSockets("drift.pbr"));
        return out;
    }();
    const auto it = all.find(preset);
    return it == all.end() ? *all.find(QStringLiteral("none")) : *it;
}

// --- the list -----------------------------------------------------------------------------------

QList<NodeDef> valueNodes()
{
    const QString category = QStringLiteral("values");
    const QString accent = QStringLiteral("blue");
    const SocketDef value = socket("value", QT_TRANSLATE_NOOP("SceneGraph", "Value"), SocketType::Number);
    const auto axis = [](const char *id, const char *label) { return number(id, label, {0.0, {-100.0, 100.0}, 0.1}); };
    const auto plain = [](const char *id, const char *label, double def) {
        return number(id, label, {def, {-100.0, 100.0}, 0.1});
    };
    return {
        {QStringLiteral("number"), english(QT_TRANSLATE_NOOP("SceneGraph", "Number")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "One number, to feed several inputs or to expose")), accent,
         {QStringLiteral("value"), QStringLiteral("float"), QStringLiteral("constant")},
         {plain("value", QT_TRANSLATE_NOOP("SceneGraph", "Value"), 0.0)}, {value}, {}, emitNumber},
        {QStringLiteral("vector"), english(QT_TRANSLATE_NOOP("SceneGraph", "Combine vector")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "A vector from three numbers")), accent,
         {QStringLiteral("xyz"), QStringLiteral("vec3"), QStringLiteral("join")},
         {axis("x", QT_TRANSLATE_NOOP("SceneGraph", "X")), axis("y", QT_TRANSLATE_NOOP("SceneGraph", "Y")),
          axis("z", QT_TRANSLATE_NOOP("SceneGraph", "Z"))},
         {socket("vector", QT_TRANSLATE_NOOP("SceneGraph", "Vector"), SocketType::Vec3)}, {}, emitVector},
        {QStringLiteral("split"), english(QT_TRANSLATE_NOOP("SceneGraph", "Split vector")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "The three numbers of a vector")), accent,
         {QStringLiteral("xyz"), QStringLiteral("vec3"), QStringLiteral("separate")},
         {vec3("vector", QT_TRANSLATE_NOOP("SceneGraph", "Vector"), {0.0, 0.0, 0.0}, {-100.0, 100.0}, 0.1)},
         {socket("x", QT_TRANSLATE_NOOP("SceneGraph", "X"), SocketType::Number),
          socket("y", QT_TRANSLATE_NOOP("SceneGraph", "Y"), SocketType::Number),
          socket("z", QT_TRANSLATE_NOOP("SceneGraph", "Z"), SocketType::Number)},
         {}, emitSplit},
        {QStringLiteral("color"), english(QT_TRANSLATE_NOOP("SceneGraph", "Color")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "One color, to feed several inputs or to expose")), accent,
         {QStringLiteral("colour"), QStringLiteral("rgb"), QStringLiteral("tint")},
         {color("color", QT_TRANSLATE_NOOP("SceneGraph", "Color"), white())},
         {socket("color", QT_TRANSLATE_NOOP("SceneGraph", "Color"), SocketType::Color)}, {}, emitColor},
        {QStringLiteral("time"), english(QT_TRANSLATE_NOOP("SceneGraph", "Time")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Seconds since the start of the clip, times the speed")), accent,
         {QStringLiteral("clock"), QStringLiteral("animate"), QStringLiteral("seconds")},
         {number("speed", QT_TRANSLATE_NOOP("SceneGraph", "Speed"), {1.0, {-4.0, 4.0}, 0.01}),
          number("offset", QT_TRANSLATE_NOOP("SceneGraph", "Offset"), {0.0, {-10.0, 10.0}, 0.1, {-kInf, kInf}, "s"})},
         {socket("time", QT_TRANSLATE_NOOP("SceneGraph", "Time"), SocketType::Number)}, {}, emitTime},
        {QStringLiteral("canvas"), english(QT_TRANSLATE_NOOP("SceneGraph", "Canvas")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "The size of the video frame in pixels, to fit a scene to it")), accent,
         {QStringLiteral("resolution"), QStringLiteral("frame"), QStringLiteral("aspect"), QStringLiteral("fit")}, {},
         {socket("width", QT_TRANSLATE_NOOP("SceneGraph", "Width"), SocketType::Number),
          socket("height", QT_TRANSLATE_NOOP("SceneGraph", "Height"), SocketType::Number)}, {}, emitCanvas},
        {QStringLiteral("math"), english(QT_TRANSLATE_NOOP("SceneGraph", "Math")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Calculates with one or two numbers")), accent,
         {QStringLiteral("add"), QStringLiteral("multiply"), QStringLiteral("sine"), QStringLiteral("calculate")},
         {plain("a", QT_TRANSLATE_NOOP("SceneGraph", "A"), 0.0), plain("b", QT_TRANSLATE_NOOP("SceneGraph", "B"), 0.0)}, {value},
         {choice("op", QT_TRANSLATE_NOOP("SceneGraph", "Operation"), QStringLiteral("add"),
                 {item("add", QT_TRANSLATE_NOOP("SceneGraph", "Add")),
                  item("subtract", QT_TRANSLATE_NOOP("SceneGraph", "Subtract")),
                  item("multiply", QT_TRANSLATE_NOOP("SceneGraph", "Multiply")),
                  item("divide", QT_TRANSLATE_NOOP("SceneGraph", "Divide")),
                  item("modulo", QT_TRANSLATE_NOOP("SceneGraph", "Modulo")),
                  item("power", QT_TRANSLATE_NOOP("SceneGraph", "Power")),
                  item("min", QT_TRANSLATE_NOOP("SceneGraph", "Minimum")),
                  item("max", QT_TRANSLATE_NOOP("SceneGraph", "Maximum")),
                  item("sine", QT_TRANSLATE_NOOP("SceneGraph", "Sine of A in degrees")),
                  item("cosine", QT_TRANSLATE_NOOP("SceneGraph", "Cosine of A in degrees")),
                  item("absolute", QT_TRANSLATE_NOOP("SceneGraph", "Absolute")),
                  item("floor", QT_TRANSLATE_NOOP("SceneGraph", "Round down"))})},
         emitMath},
        {QStringLiteral("noise"), english(QT_TRANSLATE_NOOP("SceneGraph", "Noise")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "A smooth random number for a position")), accent,
         {QStringLiteral("random"), QStringLiteral("perlin"), QStringLiteral("wiggle")},
         {vec3("position", QT_TRANSLATE_NOOP("SceneGraph", "Position"), {0.0, 0.0, 0.0}, {-10.0, 10.0}, 0.01),
          number("frequency", QT_TRANSLATE_NOOP("SceneGraph", "Frequency"), {1.0, {0.0, 10.0}, 0.01}),
          integer("octaves", QT_TRANSLATE_NOOP("SceneGraph", "Detail"), 1, 1, 8),
          number("amplitude", QT_TRANSLATE_NOOP("SceneGraph", "Amplitude"), {1.0, {0.0, 100.0}, 0.1})},
         {value}, {noiseKind()}, emitNoise},
        {QStringLiteral("remap"), english(QT_TRANSLATE_NOOP("SceneGraph", "Remap")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Moves a number from one range to another")), accent,
         {QStringLiteral("map range"), QStringLiteral("scale"), QStringLiteral("clamp")},
         {plain("value", QT_TRANSLATE_NOOP("SceneGraph", "Value"), 0.0),
          plain("from_min", QT_TRANSLATE_NOOP("SceneGraph", "From minimum"), 0.0),
          plain("from_max", QT_TRANSLATE_NOOP("SceneGraph", "From maximum"), 1.0),
          plain("to_min", QT_TRANSLATE_NOOP("SceneGraph", "To minimum"), 0.0),
          plain("to_max", QT_TRANSLATE_NOOP("SceneGraph", "To maximum"), 1.0)},
         {value}, {option("clamp", QT_TRANSLATE_NOOP("SceneGraph", "Clamp"), OptionKind::Toggle, true)}, emitRemap},
    };
}

QList<NodeDef> geometryNodes()
{
    const QString category = QStringLiteral("geometry");
    const QString make = QStringLiteral("emerald");
    const QString change = QStringLiteral("cyan");
    // Parts of the length, from the end that stays.
    const SocketDef deformFrom = number("from", QT_TRANSLATE_NOOP("SceneGraph", "Begins at"), {0.0, {0.0, 1.0}, 0.01});
    const SocketDef deformTo = number("to", QT_TRANSLATE_NOOP("SceneGraph", "Ends at"), {1.0, {0.0, 1.0}, 0.01});
    const OptionDef deformAxis = choice("axis", QT_TRANSLATE_NOOP("SceneGraph", "Axis"), QStringLiteral("y"),
                                        {item("x", QT_TRANSLATE_NOOP("SceneGraph", "X")), item("y", QT_TRANSLATE_NOOP("SceneGraph", "Y")),
                                         item("z", QT_TRANSLATE_NOOP("SceneGraph", "Z"))});
    const OptionDef deformFlip = option("flip", QT_TRANSLATE_NOOP("SceneGraph", "Hold the other end"), OptionKind::Toggle, false);
    return {
        {QStringLiteral("plane"), english(QT_TRANSLATE_NOOP("SceneGraph", "Plane")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "A flat rectangle facing the viewer")), make,
         {QStringLiteral("grid"), QStringLiteral("floor"), QStringLiteral("rectangle")},
         {pixels("width", QT_TRANSLATE_NOOP("SceneGraph", "Width"), 600, 4000), pixels("height", QT_TRANSLATE_NOOP("SceneGraph", "Height"), 600, 4000),
          integer("columns", QT_TRANSLATE_NOOP("SceneGraph", "Columns"), 1, 1, 1000), integer("rows", QT_TRANSLATE_NOOP("SceneGraph", "Rows"), 1, 1, 1000)},
         {geometryOut()}, {}, emitPlane},
        {QStringLiteral("box"), english(QT_TRANSLATE_NOOP("SceneGraph", "Box")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "A box with sharp edges")), make, {QStringLiteral("cube")},
         {pixels("width", QT_TRANSLATE_NOOP("SceneGraph", "Width"), 240, 2000), pixels("height", QT_TRANSLATE_NOOP("SceneGraph", "Height"), 240, 2000),
          pixels("depth", QT_TRANSLATE_NOOP("SceneGraph", "Depth"), 240, 2000), cells("segments", QT_TRANSLATE_NOOP("SceneGraph", "Segments"))},
         {geometryOut()}, {}, emitBox},
        {QStringLiteral("sphere"), english(QT_TRANSLATE_NOOP("SceneGraph", "Sphere")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "A ball")), make, {QStringLiteral("ball"), QStringLiteral("globe")},
         {pixels("radius", QT_TRANSLATE_NOOP("SceneGraph", "Radius"), 140, 1000), integer("segments", QT_TRANSLATE_NOOP("SceneGraph", "Segments"), 48, 3, 512),
          integer("rings", QT_TRANSLATE_NOOP("SceneGraph", "Rings"), 24, 2, 512)},
         {geometryOut()}, {}, emitSphere},
        {QStringLiteral("cylinder"), english(QT_TRANSLATE_NOOP("SceneGraph", "Cylinder")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "An upright cylinder with caps")), make, {QStringLiteral("tube"), QStringLiteral("disc")},
         {pixels("radius", QT_TRANSLATE_NOOP("SceneGraph", "Radius"), 100, 1000), pixels("height", QT_TRANSLATE_NOOP("SceneGraph", "Height"), 240, 2000),
          integer("segments", QT_TRANSLATE_NOOP("SceneGraph", "Segments"), 48, 3, 512), integer("rings", QT_TRANSLATE_NOOP("SceneGraph", "Rings"), 1, 1, 1000)},
         {geometryOut()}, {}, emitCylinder},
        {QStringLiteral("torus"), english(QT_TRANSLATE_NOOP("SceneGraph", "Torus")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "A ring lying flat")), make, {QStringLiteral("ring"), QStringLiteral("donut")},
         {pixels("radius", QT_TRANSLATE_NOOP("SceneGraph", "Radius"), 140, 1000), pixels("thickness", QT_TRANSLATE_NOOP("SceneGraph", "Thickness"), 40, 500),
          integer("segments", QT_TRANSLATE_NOOP("SceneGraph", "Segments"), 64, 3, 512), integer("sides", QT_TRANSLATE_NOOP("SceneGraph", "Sides"), 24, 3, 256)},
         {geometryOut()}, {}, emitTorus},
        {QStringLiteral("line"), english(QT_TRANSLATE_NOOP("SceneGraph", "Line")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "A thin line between two positions, or through points")), make,
         {QStringLiteral("path"), QStringLiteral("stroke")},
         {position("start", QT_TRANSLATE_NOOP("SceneGraph", "Start"), {-200.0, 0.0, 0.0}),
          position("end", QT_TRANSLATE_NOOP("SceneGraph", "End"), {200.0, 0.0, 0.0}),
          socket("points", QT_TRANSLATE_NOOP("SceneGraph", "Points"), SocketType::Points)},
         {geometryOut()}, {}, emitLine},
        {QStringLiteral("model"), english(QT_TRANSLATE_NOOP("SceneGraph", "glTF model")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "A .glb file of the scene, with its materials")), make,
         {QStringLiteral("glb"), QStringLiteral("gltf"), QStringLiteral("import"), QStringLiteral("mesh")},
         {pixels("size", QT_TRANSLATE_NOOP("SceneGraph", "Width"), 300, 2000)}, {geometryOut()},
         {option("file", QT_TRANSLATE_NOOP("SceneGraph", "File"), OptionKind::Model, QString())}, emitModel},
        {QStringLiteral("text"), english(QT_TRANSLATE_NOOP("SceneGraph", "Text")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Letters with depth and a bevelled edge")), make,
         {QStringLiteral("title"), QStringLiteral("letters"), QStringLiteral("type"), QStringLiteral("font")},
         {socket("material", QT_TRANSLATE_NOOP("SceneGraph", "Material"), SocketType::Material),
          socket("side_material", QT_TRANSLATE_NOOP("SceneGraph", "Side material"), SocketType::Material),
          socket("bevel_material", QT_TRANSLATE_NOOP("SceneGraph", "Bevel material"), SocketType::Material)},
         {geometryOut()},
         {option("text", QT_TRANSLATE_NOOP("SceneGraph", "Text"), OptionKind::Text,
                 QString::fromLatin1(QT_TRANSLATE_NOOP("SceneGraph", "Text"))),
          option("font", QT_TRANSLATE_NOOP("SceneGraph", "Font"), OptionKind::Font, QStringLiteral("Inter")),
          countChoice("weight", QT_TRANSLATE_NOOP("SceneGraph", "Weight"), 700, 100, 900, 100),
          option("italic", QT_TRANSLATE_NOOP("SceneGraph", "Italic"), OptionKind::Toggle, false),
          numberOption("size", QT_TRANSLATE_NOOP("SceneGraph", "Size"), 200, drift::kMinProceduralTextSize,
                       drift::kMaxProceduralTextSize, 1),
          choice("align", QT_TRANSLATE_NOOP("SceneGraph", "Alignment"), QStringLiteral("center"),
                 {item("left", QT_TRANSLATE_NOOP("SceneGraph", "Left")), item("center", QT_TRANSLATE_NOOP("SceneGraph", "Center")),
                  item("right", QT_TRANSLATE_NOOP("SceneGraph", "Right"))}),
          numberOption("depth", QT_TRANSLATE_NOOP("SceneGraph", "Depth"), 40, 0, drift::kMaxProceduralTextDepth, 1),
          numberOption("bevel", QT_TRANSLATE_NOOP("SceneGraph", "Bevel"), 4, 0, drift::kMaxProceduralTextBevel, 0.5),
          countChoice("bevelSegments", QT_TRANSLATE_NOOP("SceneGraph", "Bevel segments"), 3, 1,
                      drift::kMaxProceduralTextBevelSegments, 1)},
         emitText},
        {QStringLiteral("point_grid"), english(QT_TRANSLATE_NOOP("SceneGraph", "Point grid")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Points in rows and columns")), make, {QStringLiteral("points"), QStringLiteral("array")},
         {pixels("width", QT_TRANSLATE_NOOP("SceneGraph", "Width"), 600, 4000), pixels("height", QT_TRANSLATE_NOOP("SceneGraph", "Height"), 600, 4000),
          integer("columns", QT_TRANSLATE_NOOP("SceneGraph", "Columns"), 10, 2, 1000), integer("rows", QT_TRANSLATE_NOOP("SceneGraph", "Rows"), 10, 2, 1000)},
         {pointsOut()}, {}, emitPointGrid},
        {QStringLiteral("points_from"), english(QT_TRANSLATE_NOOP("SceneGraph", "Points from geometry")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "The positions of all vertices")), change, {QStringLiteral("vertices")},
         {geometryIn()}, {pointsOut()}, {}, emitPointsFrom},
        {QStringLiteral("points_show"), english(QT_TRANSLATE_NOOP("SceneGraph", "Show points")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Draws points as small dots")), change, {QStringLiteral("dots"), QStringLiteral("particles")},
         {required(socket("points", QT_TRANSLATE_NOOP("SceneGraph", "Points"), SocketType::Points))}, {geometryOut()}, {}, emitPointsShow},
        {QStringLiteral("transform"), english(QT_TRANSLATE_NOOP("SceneGraph", "Transform")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Moves, rotates and scales")), change,
         {QStringLiteral("move"), QStringLiteral("rotate"), QStringLiteral("scale"), QStringLiteral("position")},
         {geometryIn(), position("translate", QT_TRANSLATE_NOOP("SceneGraph", "Position"), {0.0, 0.0, 0.0}),
          vec3("rotate", QT_TRANSLATE_NOOP("SceneGraph", "Rotation"), {0.0, 0.0, 0.0}, {-360.0, 360.0}, 1.0, "°"),
          vec3("scale", QT_TRANSLATE_NOOP("SceneGraph", "Scale"), {1.0, 1.0, 1.0}, {0.0, 4.0}, 0.01)},
         {geometryOut()}, {}, emitTransform},
        {QStringLiteral("displace"), english(QT_TRANSLATE_NOOP("SceneGraph", "Displace")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Pushes the surface in and out with noise")), change,
         {QStringLiteral("noise"), QStringLiteral("bumps"), QStringLiteral("deform")},
         {geometryIn(), number("amount", QT_TRANSLATE_NOOP("SceneGraph", "Amount"), {20.0, {-200.0, 200.0}, 1.0, {-kInf, kInf}, "px"}),
          number("size", QT_TRANSLATE_NOOP("SceneGraph", "Bump size"), {100.0, {1.0, 1000.0}, 1.0, {0.01, kInf}, "px"}),
          integer("octaves", QT_TRANSLATE_NOOP("SceneGraph", "Detail"), 2, 1, 8),
          vec3("offset", QT_TRANSLATE_NOOP("SceneGraph", "Offset"), {0.0, 0.0, 0.0}, {-10.0, 10.0}, 0.01)},
         {geometryOut()}, {noiseKind()}, emitDisplace},
        {QStringLiteral("twist"), english(QT_TRANSLATE_NOOP("SceneGraph", "Twist")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Turns geometry about an axis, more and more along it. Needs segments along the axis")), change,
         {QStringLiteral("deform"), QStringLiteral("screw"), QStringLiteral("spiral")},
         {geometryIn(),
          angle("angle", QT_TRANSLATE_NOOP("SceneGraph", "Angle"), 90.0),
          deformFrom,
          deformTo},
         {geometryOut()}, {deformAxis, deformFlip}, emitTwist},
        {QStringLiteral("bend"), english(QT_TRANSLATE_NOOP("SceneGraph", "Bend")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Bends geometry into an arc. Needs segments along the axis")), change,
         {QStringLiteral("deform"), QStringLiteral("curve"), QStringLiteral("arc")},
         {geometryIn(),
          angle("angle", QT_TRANSLATE_NOOP("SceneGraph", "Angle"), 90.0),
          deformFrom,
          deformTo},
         {geometryOut()}, {deformAxis, deformFlip}, emitBend},
        {QStringLiteral("taper"), english(QT_TRANSLATE_NOOP("SceneGraph", "Taper")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Makes geometry thinner or thicker toward one end")), change,
         {QStringLiteral("deform"), QStringLiteral("cone"), QStringLiteral("narrow")},
         {geometryIn(),
          number("scale", QT_TRANSLATE_NOOP("SceneGraph", "Scale at the end"), {0.5, {0.0, 4.0}, 0.01, {0.0, kInf}}),
          deformFrom,
          deformTo},
         {geometryOut()}, {deformAxis, deformFlip}, emitTaper},
        {QStringLiteral("normals"), english(QT_TRANSLATE_NOOP("SceneGraph", "Smooth normals")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Shades the surface as if it were round")), change, {QStringLiteral("shading")},
         {geometryIn()}, {geometryOut()}, {}, emitNormals},
        {QStringLiteral("merge"), english(QT_TRANSLATE_NOOP("SceneGraph", "Merge")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Several geometries as one, each with its materials")), change,
         {QStringLiteral("join"), QStringLiteral("combine"), QStringLiteral("group")}, {list(geometryIn())}, {geometryOut()}, {}, emitMerge},
        {QStringLiteral("set_material"), english(QT_TRANSLATE_NOOP("SceneGraph", "Set material")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Gives geometry a material")), change, {QStringLiteral("assign"), QStringLiteral("shader")},
         {geometryIn(), socket("material", QT_TRANSLATE_NOOP("SceneGraph", "Material"), SocketType::Material)}, {geometryOut()},
         {option("only_unassigned", QT_TRANSLATE_NOOP("SceneGraph", "Only parts without a material"), OptionKind::Toggle, false)}, emitSetMaterial},
        {QStringLiteral("outline"), english(QT_TRANSLATE_NOOP("SceneGraph", "Ink outline")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Draws an ink line around closed shapes. Goes after Set material")), change,
         {QStringLiteral("toon"), QStringLiteral("cartoon"), QStringLiteral("stroke"), QStringLiteral("border")},
         {geometryIn(), color("color", QT_TRANSLATE_NOOP("SceneGraph", "Color"), QStringLiteral("#000000")),
          number("width", QT_TRANSLATE_NOOP("SceneGraph", "Width"), {3.0, {0.0, 20.0}, 0.1, {0.0, kInf}, "px"})},
         {geometryOut()}, {}, emitOutline},
    };
}

QList<NodeDef> cloneNodes()
{
    const QString category = QStringLiteral("clones");
    const QString layout = QStringLiteral("pink");
    const QString effector = QStringLiteral("orange");
    const QString falloff = QStringLiteral("indigo");
    const SocketDef clonesIn = required(clonesSocket());
    const SocketDef field = socket("field", QT_TRANSLATE_NOOP("SceneGraph", "Field"), SocketType::Field);
    const SocketDef strength = number("strength", QT_TRANSLATE_NOOP("SceneGraph", "Strength"), {1.0, {0.0, 1.0}, 0.01});
    const SocketDef move = vec3("position", QT_TRANSLATE_NOOP("SceneGraph", "Position"), {0.0, 0.0, 0.0}, {-500.0, 500.0}, 1.0, "px");
    const SocketDef turn = vec3("rotation", QT_TRANSLATE_NOOP("SceneGraph", "Rotation"), {0.0, 0.0, 0.0}, {-360.0, 360.0}, 1.0, "°");
    const SocketDef grow = vec3("scale", QT_TRANSLATE_NOOP("SceneGraph", "Added scale"), {0.0, 0.0, 0.0}, {-1.0, 3.0}, 0.01);
    const SocketDef center = position("center", QT_TRANSLATE_NOOP("SceneGraph", "Center"), {0.0, 0.0, 0.0});
    const SocketDef inner = number("inner", QT_TRANSLATE_NOOP("SceneGraph", "Full up to"), {0.0, {0.0, 1.0}, 0.01, {0.0, 1.0}});
    const SocketDef both = socket("and", QT_TRANSLATE_NOOP("SceneGraph", "Times field"), SocketType::Field);
    const OptionDef smooth = option("smooth", QT_TRANSLATE_NOOP("SceneGraph", "Smooth"), OptionKind::Toggle, true);
    const OptionDef invert = option("invert", QT_TRANSLATE_NOOP("SceneGraph", "Invert"), OptionKind::Toggle, false);
    return {
        {QStringLiteral("cloner"), english(QT_TRANSLATE_NOOP("SceneGraph", "Cloner")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Repeats geometry at every place of a layout")), layout,
         {QStringLiteral("duplicate"), QStringLiteral("copies"), QStringLiteral("instances"), QStringLiteral("array"), QStringLiteral("mograph")},
         {geometryIn(), clonesSocket()},
         {geometryOut()}, {}, emitCloner},
        {QStringLiteral("clone_grid"), english(QT_TRANSLATE_NOOP("SceneGraph", "Grid layout")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Places for clones in columns, rows and layers")), layout,
         {QStringLiteral("array"), QStringLiteral("matrix"), QStringLiteral("cloner")},
         {cloneCount("columns", QT_TRANSLATE_NOOP("SceneGraph", "Columns"), 5, 50),
          cloneCount("rows", QT_TRANSLATE_NOOP("SceneGraph", "Rows"), 5, 50),
          cloneCount("layers", QT_TRANSLATE_NOOP("SceneGraph", "Layers"), 1, 50),
          vec3("spacing", QT_TRANSLATE_NOOP("SceneGraph", "Spacing"), {100.0, 100.0, 100.0}, {0.0, 1000.0}, 1.0, "px")},
         {clonesSocket()}, {}, emitCloneGrid},
        {QStringLiteral("clone_linear"), english(QT_TRANSLATE_NOOP("SceneGraph", "Row")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Places for clones one after the other")), layout,
         {QStringLiteral("linear"), QStringLiteral("line"), QStringLiteral("array"), QStringLiteral("stack"), QStringLiteral("stairs"), QStringLiteral("cloner")},
         {cloneCount("count", QT_TRANSLATE_NOOP("SceneGraph", "Count"), 5, 100),
          vec3("step", QT_TRANSLATE_NOOP("SceneGraph", "Step"), {100.0, 0.0, 0.0}, {-1000.0, 1000.0}, 1.0, "px")},
         {clonesSocket()}, {}, emitCloneRow},
        {QStringLiteral("clone_radial"), english(QT_TRANSLATE_NOOP("SceneGraph", "Ring")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Places for clones on a circle that faces the viewer")), layout,
         {QStringLiteral("radial"), QStringLiteral("circle"), QStringLiteral("array"), QStringLiteral("cloner")},
         {cloneCount("count", QT_TRANSLATE_NOOP("SceneGraph", "Count"), 12, 100),
          pixels("radius", QT_TRANSLATE_NOOP("SceneGraph", "Radius"), 300, 2000),
          angle("start", QT_TRANSLATE_NOOP("SceneGraph", "Start angle"), 0.0),
          angle("sweep", QT_TRANSLATE_NOOP("SceneGraph", "Sweep"), 360.0)},
         {clonesSocket()}, {alignOption(QT_TRANSLATE_NOOP("SceneGraph", "Turn outward"))}, emitCloneRing},
        {QStringLiteral("clone_surface"), english(QT_TRANSLATE_NOOP("SceneGraph", "On surface")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Random places for clones on geometry, even over its area")), layout,
         {QStringLiteral("scatter"), QStringLiteral("distribute"), QStringLiteral("random"), QStringLiteral("grass"), QStringLiteral("cloner")},
         {geometryIn(),
          cloneCount("count", QT_TRANSLATE_NOOP("SceneGraph", "Count"), 200, 2000),
          seedIn()},
         {clonesSocket()}, {alignOption(QT_TRANSLATE_NOOP("SceneGraph", "Stand on the surface"))}, emitCloneSurface},
        {QStringLiteral("clone_path"), english(QT_TRANSLATE_NOOP("SceneGraph", "Along path")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Places for clones evenly along a line through points")), layout,
         {QStringLiteral("spline"), QStringLiteral("curve"), QStringLiteral("follow"), QStringLiteral("cloner")},
         {required(socket("points", QT_TRANSLATE_NOOP("SceneGraph", "Points"), SocketType::Points)),
          cloneCount("count", QT_TRANSLATE_NOOP("SceneGraph", "Count"), 20, 200),
          number("offset", QT_TRANSLATE_NOOP("SceneGraph", "Offset"), {0.0, {-1.0, 1.0}, 0.01})},
         {clonesSocket()}, {alignOption(QT_TRANSLATE_NOOP("SceneGraph", "Turn along the path")),
          option("closed", QT_TRANSLATE_NOOP("SceneGraph", "Closed"), OptionKind::Toggle, false),
          option("loop", QT_TRANSLATE_NOOP("SceneGraph", "Start again at the end"), OptionKind::Toggle, false)}, emitClonePath},
        {QStringLiteral("fx_plain"), english(QT_TRANSLATE_NOOP("SceneGraph", "Plain effector")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Moves, turns and grows all clones, or those a field reaches")), effector,
         {QStringLiteral("offset"), QStringLiteral("transform"), QStringLiteral("falloff")},
         {clonesIn, move, turn, grow, strength, field},
         {clonesSocket()}, {}, emitPlainEffector},
        {QStringLiteral("fx_step"), english(QT_TRANSLATE_NOOP("SceneGraph", "Step effector")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Changes the clones little by little, from the first to the last")), effector,
         {QStringLiteral("stagger"), QStringLiteral("gradual"), QStringLiteral("progressive"), QStringLiteral("ramp")},
         {clonesIn, move, turn, grow, strength, field},
         {clonesSocket()}, {}, emitStepEffector},
        {QStringLiteral("fx_random"), english(QT_TRANSLATE_NOOP("SceneGraph", "Random effector")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Changes every clone by its own random amount")), effector,
         {QStringLiteral("scatter"), QStringLiteral("jitter"), QStringLiteral("variation")},
         {clonesIn, move, turn, grow, strength, field,
          seedIn()},
         {clonesSocket()}, {}, emitRandomEffector},
        {QStringLiteral("fx_noise"), english(QT_TRANSLATE_NOOP("SceneGraph", "Noise effector")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Changes the clones in soft waves; animate the offset to make them flow")), effector,
         {QStringLiteral("wave"), QStringLiteral("turbulence"), QStringLiteral("perlin"), QStringLiteral("wiggle")},
         {clonesIn, move, turn, grow, strength, field,
          number("size", QT_TRANSLATE_NOOP("SceneGraph", "Wave size"), {100.0, {1.0, 2000.0}, 1.0, {0.01, kInf}, "px"}),
          integer("octaves", QT_TRANSLATE_NOOP("SceneGraph", "Detail"), 1, 1, 8),
          vec3("offset", QT_TRANSLATE_NOOP("SceneGraph", "Offset"), {0.0, 0.0, 0.0}, {-10.0, 10.0}, 0.01)},
         {clonesSocket()}, {noiseKind()}, emitNoiseEffector},
        {QStringLiteral("fx_color"), english(QT_TRANSLATE_NOOP("SceneGraph", "Color effector")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Colors the clones, or those a field reaches")), effector,
         {QStringLiteral("colour"), QStringLiteral("tint"), QStringLiteral("paint")},
         {clonesIn,
          color("color", QT_TRANSLATE_NOOP("SceneGraph", "Color"), QStringLiteral("#ff8000")),
          number("strength", QT_TRANSLATE_NOOP("SceneGraph", "Strength"), {1.0, {0.0, 1.0}, 0.01, {0.0, 1.0}}),
          field},
         {clonesSocket()}, {}, emitColorEffector},
        {QStringLiteral("field_sphere"), english(QT_TRANSLATE_NOOP("SceneGraph", "Sphere field")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Limits an effector to a ball: full in its center, nothing outside")), falloff,
         {QStringLiteral("falloff"), QStringLiteral("mask"), QStringLiteral("weight")},
         {center, number("radius", QT_TRANSLATE_NOOP("SceneGraph", "Radius"), {300.0, {0.0, 2000.0}, 1.0, {0.0, kInf}, "px"}),
          inner, both},
         {field}, {smooth, invert}, emitSphereField},
        {QStringLiteral("field_box"), english(QT_TRANSLATE_NOOP("SceneGraph", "Box field")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Limits an effector to a box: full in its center, nothing outside")), falloff,
         {QStringLiteral("falloff"), QStringLiteral("mask"), QStringLiteral("weight"), QStringLiteral("cube")},
         {center,
          vec3("size", QT_TRANSLATE_NOOP("SceneGraph", "Size"), {400.0, 400.0, 400.0}, {0.0, 4000.0}, 1.0, "px"),
          inner, both},
         {field}, {smooth, invert}, emitBoxField},
        {QStringLiteral("field_linear"), english(QT_TRANSLATE_NOOP("SceneGraph", "Linear field")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Lets an effector grow from nothing at one position to full at another")), falloff,
         {QStringLiteral("falloff"), QStringLiteral("mask"), QStringLiteral("weight"), QStringLiteral("gradient"), QStringLiteral("sweep")},
         {position("from", QT_TRANSLATE_NOOP("SceneGraph", "From"), {-300.0, 0.0, 0.0}),
          position("to", QT_TRANSLATE_NOOP("SceneGraph", "To"), {300.0, 0.0, 0.0}),
          both},
         {field}, {smooth, invert}, emitLinearField},
    };
}

QList<NodeDef> materialNodes()
{
    return {
        materialNode("pbr", QT_TRANSLATE_NOOP("SceneGraph", "PBR"), "drift.pbr",
                     QT_TRANSLATE_NOOP("SceneGraph", "A realistic surface: metal, plastic, glass"),
                     {QStringLiteral("metal"), QStringLiteral("glass"), QStringLiteral("plastic"), QStringLiteral("gold")},
                     {presetOption()}, emitPbr),
        materialNode("matcap", QT_TRANSLATE_NOOP("SceneGraph", "Matcap"), "drift.matcap",
                     QT_TRANSLATE_NOOP("SceneGraph", "Fixed studio shading that ignores lights"), {QStringLiteral("clay")},
                     {option("image", QT_TRANSLATE_NOOP("SceneGraph", "Image"), OptionKind::Image, QString())}, emitMatcap),
        materialNode("toon", QT_TRANSLATE_NOOP("SceneGraph", "Toon"), "drift.toon",
                     QT_TRANSLATE_NOOP("SceneGraph", "Cartoon shading in flat bands"), {QStringLiteral("cel"), QStringLiteral("cartoon")}, {}, emitToon),
        materialNode("unlit", QT_TRANSLATE_NOOP("SceneGraph", "Unlit"), "drift.unlit",
                     QT_TRANSLATE_NOOP("SceneGraph", "A plain color without shading"), {QStringLiteral("flat")}, {}, emitUnlit),
        materialNode("wireframe", QT_TRANSLATE_NOOP("SceneGraph", "Wireframe"), "drift.wireframe",
                     QT_TRANSLATE_NOOP("SceneGraph", "Only the edges of the triangles"), {QStringLiteral("lines"), QStringLiteral("edges")}, {}, emitWireframe),
    };
}

QList<NodeDef> sceneNodes()
{
    const QString category = QStringLiteral("scene");
    const QString accent = QStringLiteral("amber");
    const SocketDef light = socket("light", QT_TRANSLATE_NOOP("SceneGraph", "Light"), SocketType::Light);
    const SocketDef tint = color("color", QT_TRANSLATE_NOOP("SceneGraph", "Color"), white());
    const SocketDef intensity = number("intensity", QT_TRANSLATE_NOOP("SceneGraph", "Intensity"), {1.0, {0.0, 10.0}, 0.01});
    const SocketDef range = number("range", QT_TRANSLATE_NOOP("SceneGraph", "Range"), {0.0, {0.0, 5000.0}, 1.0, {0.0, kInf}, "px"});
    const SocketDef shadow = boolean("shadow", QT_TRANSLATE_NOOP("SceneGraph", "Shadow"), true);
    const SocketDef lightPosition = position("position", QT_TRANSLATE_NOOP("SceneGraph", "Position"), {0.0, -300.0, -300.0});
    const SocketDef target = position("target", QT_TRANSLATE_NOOP("SceneGraph", "Target"), {0.0, 0.0, 0.0});
    return {
        {QStringLiteral("light_point"), english(QT_TRANSLATE_NOOP("SceneGraph", "Point light")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Shines in all directions from one position")), accent, {QStringLiteral("lamp"), QStringLiteral("bulb")},
         {lightPosition, tint, intensity, range}, {light}, {}, emitPointLight},
        {QStringLiteral("light_directional"), english(QT_TRANSLATE_NOOP("SceneGraph", "Directional light")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Shines everywhere from one direction, like the sun")), accent, {QStringLiteral("sun")},
         {vec3("direction", QT_TRANSLATE_NOOP("SceneGraph", "Direction"), {0.5, 1.0, 0.6}, {-1.0, 1.0}, 0.01), tint, intensity, shadow},
         {light}, {shadowSize()}, emitDirectionalLight},
        {QStringLiteral("light_spot"), english(QT_TRANSLATE_NOOP("SceneGraph", "Spot light")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "A cone of light from a position to a target")), accent, {QStringLiteral("cone"), QStringLiteral("lamp")},
         {lightPosition, target, tint, intensity, range,
          number("angle", QT_TRANSLATE_NOOP("SceneGraph", "Angle"), {60.0, {1.0, 170.0}, 1.0, {1.0, 170.0}, "°"}), shadow},
         {light}, {shadowSize()}, emitSpotLight},
        {QStringLiteral("environment"), english(QT_TRANSLATE_NOOP("SceneGraph", "Environment")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "Light and reflections from all around")), accent, {QStringLiteral("sky"), QStringLiteral("studio"), QStringLiteral("ambient")},
         {number("intensity", QT_TRANSLATE_NOOP("SceneGraph", "Intensity"), {1.0, {0.0, 4.0}, 0.01, {0.0, kInf}})},
         {socket("environment", QT_TRANSLATE_NOOP("SceneGraph", "Environment"), SocketType::Environment)},
         {choice("rig", QT_TRANSLATE_NOOP("SceneGraph", "Lighting"), QStringLiteral("studio"),
                 {item("studio", QT_TRANSLATE_NOOP("SceneGraph", "Studio")), item("three-point", QT_TRANSLATE_NOOP("SceneGraph", "Three-point")),
                  item("sunset", QT_TRANSLATE_NOOP("SceneGraph", "Sunset"))})},
         emitEnvironment},
        {QStringLiteral("camera"), english(QT_TRANSLATE_NOOP("SceneGraph", "Camera")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "A camera of its own, which makes the clip a flat layer")), accent, {QStringLiteral("view"), QStringLiteral("fov")},
         {position("position", QT_TRANSLATE_NOOP("SceneGraph", "Position"), {0.0, 0.0, -1200.0}), target,
          number("fov", QT_TRANSLATE_NOOP("SceneGraph", "Field of view"), {45.0, {1.0, 170.0}, 1.0, {1.0, 170.0}, "°"}),
          number("roll", QT_TRANSLATE_NOOP("SceneGraph", "Roll"), {0.0, {-180.0, 180.0}, 1.0, {-kInf, kInf}, "°"})},
         {socket("camera", QT_TRANSLATE_NOOP("SceneGraph", "Camera"), SocketType::Camera)}, {}, emitCamera},
        {QStringLiteral("script"), english(QT_TRANSLATE_NOOP("SceneGraph", "Script")), QStringLiteral("script"),
         english(QT_TRANSLATE_NOOP("SceneGraph", "Your own Lua code, with the inputs and outputs you give it")), QStringLiteral("pink"),
         {QStringLiteral("lua"), QStringLiteral("code"), QStringLiteral("custom")}, {}, {},
         {option("code", QT_TRANSLATE_NOOP("SceneGraph", "Code"), OptionKind::Code, QString()),
          option("inputs", QT_TRANSLATE_NOOP("SceneGraph", "Inputs"), OptionKind::Sockets, QVariantList()),
          option("outputs", QT_TRANSLATE_NOOP("SceneGraph", "Outputs"), OptionKind::Sockets, QVariantList())},
         emitScript},
        {QStringLiteral("output"), english(QT_TRANSLATE_NOOP("SceneGraph", "Output")), category,
         english(QT_TRANSLATE_NOOP("SceneGraph", "What the clip shows")), QStringLiteral("red"), {QStringLiteral("result"), QStringLiteral("render")},
         {list(geometryOut()), list(light), socket("environment", QT_TRANSLATE_NOOP("SceneGraph", "Environment"), SocketType::Environment),
          socket("camera", QT_TRANSLATE_NOOP("SceneGraph", "Camera"), SocketType::Camera),
          number("exposure", QT_TRANSLATE_NOOP("SceneGraph", "Exposure"), {1.0, {0.0, 8.0}, 0.01, {0.0, kInf}}),
          number("bloom", QT_TRANSLATE_NOOP("SceneGraph", "Bloom"), {0.0, {0.0, 2.0}, 0.01, {0.0, 4.0}}),
          number("bloomThreshold", QT_TRANSLATE_NOOP("SceneGraph", "Bloom threshold"), {1.0, {0.0, 4.0}, 0.01, {0.0, 16.0}}),
          number("bloomRadius", QT_TRANSLATE_NOOP("SceneGraph", "Bloom radius"), {0.5, {0.0, 1.0}, 0.01, {0.0, 1.0}})},
         {},
         {choice("tonemap", QT_TRANSLATE_NOOP("SceneGraph", "Tone map"), QStringLiteral("aces"),
                 {item("aces", QT_TRANSLATE_NOOP("SceneGraph", "ACES")), item("agx", QT_TRANSLATE_NOOP("SceneGraph", "AgX")),
                  item("none", QT_TRANSLATE_NOOP("SceneGraph", "None"))})},
         emitOutput},
    };
}

const QHash<QString, const NodeDef *> &byType()
{
    static const QHash<QString, const NodeDef *> index = [] {
        QHash<QString, const NodeDef *> out;
        for (const NodeDef &def : allNodeDefs())
            out.insert(def.type, &def);
        return out;
    }();
    return index;
}

// --- Script sockets -----------------------------------------------------------------------------

QVariant scriptDefault(SocketType type)
{
    switch (type) {
    case SocketType::Number: return 0.0;
    case SocketType::Vec3: return QVariantList{0.0, 0.0, 0.0};
    case SocketType::Color: return white();
    case SocketType::Bool: return false;
    default: return {};
    }
}

std::optional<QList<SocketDef>> readScriptSockets(const QVariant &value, int limit, QString *error)
{
    const auto bad = [&](const QString &message) {
        if (error)
            *error = message;
        return std::nullopt;
    };
    if (value.typeId() != QMetaType::QVariantList)
        return bad(QCoreApplication::translate("SceneGraph", "The sockets must be a list"));
    const QVariantList list = value.toList();
    if (list.size() > limit)
        return bad(QCoreApplication::translate("SceneGraph", "A Script has at most %1 of these sockets").arg(limit));
    QList<SocketDef> out;
    QSet<QString> ids;
    for (const QVariant &entry : list) {
        const QVariantMap map = entry.toMap();
        const QString id = map.value(QStringLiteral("id")).toString();
        // It becomes a Lua parameter name, so it follows the stricter rule of node ids.
        if (!isValidNodeId(id) || ids.contains(id))
            return bad(QCoreApplication::translate("SceneGraph", "\"%1\" is not a valid socket id, or is there twice").arg(id));
        ids.insert(id);
        const std::optional<SocketType> type = socketTypeFromName(map.value(QStringLiteral("type")).toString());
        if (!type || *type == SocketType::Field || *type == SocketType::Clones)
            return bad(QCoreApplication::translate("SceneGraph", "The socket \"%1\" has no valid type").arg(id));
        SocketDef s;
        s.id = id;
        s.label = cleanText(map.value(QStringLiteral("label")).toString());
        if (textLength(s.label) > kMaxTextLength)
            return bad(QCoreApplication::translate("SceneGraph", "The label of \"%1\" is too long").arg(id));
        if (s.label.isEmpty())
            s.label = id;
        s.type = *type;
        s.softMin = -100.0;
        s.softMax = 100.0;
        s.step = 0.1;
        s.def = scriptDefault(*type);
        const QVariant def = map.value(QStringLiteral("default"));
        if (def.isValid() && !def.isNull()) {
            const std::optional<QVariant> read = readSocketValue(s, def, error);
            if (!read)
                return std::nullopt;
            s.def = *read;
        }
        out.append(s);
    }
    return out;
}

} // namespace

const QList<NodeDef> &allNodeDefs()
{
    static const QList<NodeDef> defs = valueNodes() + geometryNodes() + cloneNodes() + materialNodes() + sceneNodes();
    return defs;
}

const NodeDef *nodeDef(const QString &type)
{
    return byType().value(type, nullptr);
}

QList<SocketDef> nodeInputs(const SceneNode &node)
{
    const NodeDef *def = nodeDef(node.type);
    if (!def)
        return {};
    if (node.type == QLatin1String("pbr"))
        return presetSockets(optionValue(node, QStringLiteral("preset")).toString());
    if (node.type == QLatin1String("script"))
        return readScriptSockets(optionValue(node, QStringLiteral("inputs")), kMaxScriptInputs, nullptr).value_or(QList<SocketDef>());
    return def->inputs;
}

QList<SocketDef> nodeOutputs(const SceneNode &node)
{
    const NodeDef *def = nodeDef(node.type);
    if (!def)
        return {};
    if (node.type == QLatin1String("script"))
        return readScriptSockets(optionValue(node, QStringLiteral("outputs")), kMaxScriptOutputs, nullptr).value_or(QList<SocketDef>());
    return def->outputs;
}

namespace {

std::optional<SocketDef> find(const QList<SocketDef> &sockets, const QString &id)
{
    for (const SocketDef &s : sockets)
        if (s.id == id)
            return s;
    return std::nullopt;
}

} // namespace

std::optional<SocketDef> nodeInput(const SceneNode &node, const QString &id)
{
    return find(nodeInputs(node), id);
}

std::optional<SocketDef> nodeOutput(const SceneNode &node, const QString &id)
{
    return find(nodeOutputs(node), id);
}

bool inputUsed(const SceneNode &node, const QString &input)
{
    const auto is = [&](const char *option, const char *value) {
        return optionValue(node, QLatin1String(option)).toString() == QLatin1String(value);
    };
    if (input == QLatin1String("octaves"))
        return !is("kind", "simplex");
    if (node.type == QLatin1String("math") && input == QLatin1String("b"))
        return !is("op", "sine") && !is("op", "cosine") && !is("op", "absolute") && !is("op", "floor");
    return true;
}

QVariant optionValue(const SceneNode &node, const QString &id)
{
    const auto it = node.options.find(id);
    if (it != node.options.end())
        return *it;
    const NodeDef *def = nodeDef(node.type);
    const OptionDef *option = def ? def->option(id) : nullptr;
    return option ? option->def : QVariant();
}

namespace {

constexpr std::array<std::pair<SocketType, const char *>, 12> kTypeNames{{{SocketType::Geometry, "geometry"},
                                                                          {SocketType::Points, "points"},
                                                                          {SocketType::Clones, "clones"},
                                                                          {SocketType::Field, "field"},
                                                                          {SocketType::Material, "material"},
                                                                          {SocketType::Light, "light"},
                                                                          {SocketType::Environment, "environment"},
                                                                          {SocketType::Camera, "camera"},
                                                                          {SocketType::Number, "number"},
                                                                          {SocketType::Vec3, "vec3"},
                                                                          {SocketType::Color, "color"},
                                                                          {SocketType::Bool, "bool"}}};

} // namespace

QString socketTypeName(SocketType type)
{
    for (const auto &[t, name] : kTypeNames)
        if (t == type)
            return QString::fromLatin1(name);
    return {};
}

std::optional<SocketType> socketTypeFromName(const QString &name)
{
    for (const auto &[type, text] : kTypeNames)
        if (name == QLatin1String(text))
            return type;
    return std::nullopt;
}

bool socketsConnect(SocketType from, SocketType to)
{
    return from == to || (from == SocketType::Number && (to == SocketType::Vec3 || to == SocketType::Color))
           || (from == SocketType::Points && to == SocketType::Clones);
}

std::optional<QVariant> readSocketValue(const SocketDef &socket, const QVariant &value, QString *error)
{
    const auto bad = [&](const QString &message) {
        if (error)
            *error = message;
        return std::nullopt;
    };
    const auto finite = [](const QVariant &v) -> std::optional<double> {
        const int type = v.typeId();
        if (type != QMetaType::Double && type != QMetaType::Float && type != QMetaType::Int && type != QMetaType::LongLong)
            return std::nullopt;
        const double d = v.toDouble();
        return std::isfinite(d) ? std::optional(d) : std::nullopt;
    };
    switch (socket.type) {
    case SocketType::Number: {
        const std::optional<double> v = finite(value);
        if (!v)
            return bad(QCoreApplication::translate("SceneGraph", "\"%1\" must be a number").arg(socket.id));
        if (socket.integer && *v != std::floor(*v))
            return bad(QCoreApplication::translate("SceneGraph", "\"%1\" must be a whole number").arg(socket.id));
        if (*v < socket.min || *v > socket.max) {
            if (std::isfinite(socket.max)) {
                return bad(QCoreApplication::translate("SceneGraph", "\"%1\" must be from %2 to %3")
                               .arg(socket.id, formatNumber(socket.min), formatNumber(socket.max)));
            }
            return bad(QCoreApplication::translate("SceneGraph", "\"%1\" must be %2 or more").arg(socket.id, formatNumber(socket.min)));
        }
        return QVariant(*v);
    }
    case SocketType::Vec3: {
        const QVariantList list = value.toList();
        QVariantList out;
        for (const QVariant &item : list)
            if (const std::optional<double> v = finite(item))
                out.append(*v);
        if (list.size() != 3 || out.size() != 3)
            return bad(QCoreApplication::translate("SceneGraph", "\"%1\" must be [x, y, z]").arg(socket.id));
        return QVariant(out);
    }
    case SocketType::Color: {
        const QString text = value.typeId() == QMetaType::QString ? value.toString().toLower() : QString();
        const bool ok = text.size() == 7 && text.startsWith(QLatin1Char('#'))
                        && std::all_of(text.begin() + 1, text.end(), [](QChar c) {
                               return (c >= QLatin1Char('0') && c <= QLatin1Char('9')) || (c >= QLatin1Char('a') && c <= QLatin1Char('f'));
                           });
        if (!ok)
            return bad(QCoreApplication::translate("SceneGraph", "\"%1\" must be a color as \"#rrggbb\"").arg(socket.id));
        return QVariant(text);
    }
    case SocketType::Bool:
        if (value.typeId() != QMetaType::Bool)
            return bad(QCoreApplication::translate("SceneGraph", "\"%1\" must be true or false").arg(socket.id));
        return value;
    default:
        return bad(QCoreApplication::translate("SceneGraph", "\"%1\" takes a wire, not a value").arg(socket.id));
    }
}

QVariant inputValue(const SceneNode &node, const SocketDef &socket)
{
    const auto it = node.inputs.find(socket.id);
    if (it == node.inputs.end())
        return socket.def;
    return readSocketValue(socket, *it).value_or(socket.def);
}

bool checkOption(const OptionDef &option, const QVariant &value, QString *error)
{
    const auto bad = [&](const QString &message) {
        if (error)
            *error = message;
        return false;
    };
    switch (option.kind) {
    case OptionKind::Choice: {
        QStringList names;
        for (const OptionChoice &c : option.choices) {
            const bool sameKind = (c.value.typeId() == QMetaType::QString) == (value.typeId() == QMetaType::QString);
            if (sameKind && c.value.toString() == value.toString())
                return true;
            names.append(c.value.toString());
        }
        return bad(QCoreApplication::translate("SceneGraph", "\"%1\" must be one of: %2").arg(option.id, names.join(QStringLiteral(", "))));
    }
    case OptionKind::Toggle:
        return value.typeId() == QMetaType::Bool
               || bad(QCoreApplication::translate("SceneGraph", "\"%1\" must be true or false").arg(option.id));
    case OptionKind::Model:
    case OptionKind::Image:
        return value.typeId() == QMetaType::QString
               || bad(QCoreApplication::translate("SceneGraph", "\"%1\" must be a file name").arg(option.id));
    case OptionKind::Code:
        if (value.typeId() != QMetaType::QString)
            return bad(QCoreApplication::translate("SceneGraph", "\"%1\" must be text").arg(option.id));
        return value.toString().toUtf8().size() <= kMaxScriptBytes
               || bad(QCoreApplication::translate("SceneGraph", "The code exceeds the %1 KiB limit").arg(kMaxScriptBytes / 1024));
    case OptionKind::Text: {
        if (value.typeId() != QMetaType::QString)
            return bad(QCoreApplication::translate("SceneGraph", "\"%1\" must be text").arg(option.id));
        const QString s = value.toString();
        if (textLength(s) > drift::kMaxProceduralTextLength)
            return bad(QCoreApplication::translate("SceneGraph", "The text exceeds %1 characters").arg(drift::kMaxProceduralTextLength));
        const bool control = std::any_of(s.begin(), s.end(), [](QChar c) {
            return c.category() == QChar::Other_Control && c != QLatin1Char('\n') && c != QLatin1Char('\r') && c != QLatin1Char('\t');
        });
        return !control || bad(QCoreApplication::translate("SceneGraph", "The text has control characters"));
    }
    case OptionKind::Font: {
        const QString s = value.toString();
        return (value.typeId() == QMetaType::QString && !s.trimmed().isEmpty() && s.size() <= drift::kMaxProceduralFontNameLength
                && std::none_of(s.begin(), s.end(), [](QChar c) { return c.category() == QChar::Other_Control; }))
               || bad(QCoreApplication::translate("SceneGraph", "\"%1\" must be a font family name").arg(option.id));
    }
    case OptionKind::Number: {
        const int type = value.typeId();
        const bool numeric = type == QMetaType::Double || type == QMetaType::Int || type == QMetaType::LongLong
                             || type == QMetaType::ULongLong;
        const double n = value.toDouble();
        return (numeric && std::isfinite(n) && n >= option.min && n <= option.max)
               || bad(QCoreApplication::translate("SceneGraph", "\"%1\" must be a number from %2 to %3")
                          .arg(option.id, formatNumber(option.min), formatNumber(option.max)));
    }
    case OptionKind::Sockets:
        return readScriptSockets(value, option.id == QLatin1String("inputs") ? kMaxScriptInputs : kMaxScriptOutputs, error).has_value();
    }
    return false;
}

} // namespace drift::scenegraph
