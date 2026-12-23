#pragma once

#include "app/scenegraph/SceneCompiler.h"
#include "app/scenegraph/SceneNodeDef.h"

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QSet>

#include <optional>

// How each node writes its Lua. One function per node type, registered in SceneRegistry.cpp.
namespace drift::scenegraph {

// Local functions at the top of main.lua, written when a node uses them. The order is the order in
// the file, so one may only call those above it.
enum class Helper {
    Whole,
    Vec,
    Copied,
    Scaled,
    Faded,
    Toward,
    Rolled,
    Centred,
    Sampled,
    Remap,
    Part,
    Each,
    Join,
    Baked,
    Smooth,
    Placed,
    Move,
    Positions,
    GltfMaterial,
    Model,
    TextParts,
    Unshared,
    AsValue,
    AsGeometry,
    Draw,
    Count
};

QByteArray helperSource(Helper helper);

// A wire into one of the node's inputs.
struct EmitWire
{
    QString lua; // reads the value
    SocketType type = SocketType::Number;
    QString nodeType;
};

// What an emitter sees of its node. The compiler has checked the values, the options and the wires.
//
// Every number a node hands on is a Lua float: two integers would multiply with a 64-bit wrap-around.
// That is what real() is for.
class EmitContext
{
public:
    const SceneNode *node = nullptr;
    QList<SocketDef> inputs;
    QList<SocketDef> outputs;
    QHash<QString, QList<EmitWire>> wires;
    // By input, or input.component for one number of a vec3.
    QHash<QString, QString> exposedKeys;

    QStringList lines;
    int codeLine = -1; // index in `lines` of a Script node's code
    QSet<int> helpers;
    QList<NodeError> warnings;
    // The manifest "texts" entry of this node, named after it.
    std::optional<QJsonObject> textEntry;

    const SocketDef &input(const QString &id) const;
    bool wired(const QString &id) const { return wires.contains(id); }
    // Neither wired nor exposed, with the default value.
    bool untouched(const QString &id) const;
    // The number when it is known now.
    std::optional<double> literal(const QString &id) const;

    // Lua expressions for an input's value. number() rounds and clamps an integer that is not known
    // now; bounded() clamps the others, for inputs whose range the native call insists on.
    QString number(const QString &id);
    QString bounded(const QString &id);
    QString real(const QString &id); // a literal with a decimal point, in brackets when negative
    QString vec3(const QString &id);
    QString color(const QString &id);
    QString boolean(const QString &id) const;
    QString wire(const QString &id) const; // the only one, or empty
    QStringList list(const QString &id) const;
    // A geometry input. Empty when nothing is connected, with a warning when it is required.
    QString geometry(const QString &id);

    QVariant option(const QString &id) const;

    QString id() const { return node->id; }
    QString target(const QString &output = {}) const; // v.id, or v["id.output"] with several outputs
    void add(const QString &line) { lines.append(line); }
    void assign(const QString &expression) { add(target() + QStringLiteral(" = ") + expression); }
    void use(Helper helper);
    void warn(const QString &input, const QString &code, const QString &message);
};

// The only way for a string from the document to get into Lua code.
QString luaString(const QString &text);
QString luaVector(const QString &x, const QString &y, const QString &z);
QString luaOutput(const SceneNode &node, const QList<SocketDef> &outputs, const QString &output);
// The line above a Script's code, without what it is assigned to.
QString scriptHeader(const QList<SocketDef> &inputs);

void emitNumber(EmitContext &c);
void emitVector(EmitContext &c);
void emitSplit(EmitContext &c);
void emitColor(EmitContext &c);
void emitTime(EmitContext &c);
void emitMath(EmitContext &c);
void emitNoise(EmitContext &c);
void emitRemap(EmitContext &c);

void emitPlane(EmitContext &c);
void emitBox(EmitContext &c);
void emitSphere(EmitContext &c);
void emitCylinder(EmitContext &c);
void emitTorus(EmitContext &c);
void emitLine(EmitContext &c);
void emitModel(EmitContext &c);
void emitText(EmitContext &c); // SceneEmitText.cpp
void emitPointGrid(EmitContext &c);
void emitPointsFrom(EmitContext &c);
void emitPointsShow(EmitContext &c);
void emitTransform(EmitContext &c);
void emitDisplace(EmitContext &c);
void emitNormals(EmitContext &c);
void emitMerge(EmitContext &c);
void emitSetMaterial(EmitContext &c);

void emitPbr(EmitContext &c);
void emitMatcap(EmitContext &c);
void emitToon(EmitContext &c);
void emitUnlit(EmitContext &c);
void emitWireframe(EmitContext &c);

void emitPointLight(EmitContext &c);
void emitDirectionalLight(EmitContext &c);
void emitSpotLight(EmitContext &c);
void emitEnvironment(EmitContext &c);
void emitCamera(EmitContext &c);
void emitScript(EmitContext &c);
void emitOutput(EmitContext &c);

} // namespace drift::scenegraph
