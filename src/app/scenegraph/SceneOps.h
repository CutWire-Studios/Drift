#pragma once

#include "app/scenegraph/SceneDoc.h"

#include <QHash>

#include <optional>

// The only way to change a scene graph. Mouse edits, paste and MCP all come through here.
namespace drift::scenegraph {

inline constexpr int kMaxOps = 500;

// One flat struct for every kind; each reads the fields named beside it.
struct SceneOp
{
    enum class Kind {
        Add,        // type, node?, title?, inputs, options, x?, y?
        Set,        // node, title?, inputs, options, force
        Remove,     // node, force
        Connect,    // from, to, index?
        Disconnect, // to, from?
        Expose,     // input, key?, label?, min?, max?, step?, group?
        Unexpose,   // key, force
        Move,       // node, x, y
    };

    Kind kind = Kind::Add;
    QString node;
    QString type;
    std::optional<QString> title;
    QVariantMap inputs;  // a null value puts the default back
    QVariantMap options; // likewise
    std::optional<double> x;
    std::optional<double> y;
    QString from; // "node.socket"
    QString to;
    std::optional<int> index; // place in a list input, from 0; at the end without one
    QString input;            // "node.input", or "node.input.x" for one number of a vec3
    QString key;
    std::optional<QString> label;
    std::optional<QString> group;
    std::optional<double> min;
    std::optional<double> max;
    std::optional<double> step;
    bool force = false; // take away parameters that clips use
};

struct EditContext
{
    // How many clips hold a value or keyframes for a manifest parameter. Generated keys avoid these,
    // and taking one away is refused as "in_use" unless the op says force.
    QHash<QString, int> keyUses;
};

struct EditResult
{
    SceneDoc doc; // unchanged on failure
    // "bad_args", "not_found", "unknown_type", "type_mismatch", "cycle", "in_use" or "limit"
    QString code;
    QString message;
    int opIndex = -1;
    QStringList created;     // node ids, in the order of the ops
    QStringList exposedKeys; // keys new in this batch

    bool ok() const { return code.isEmpty(); }
};

// What New scene makes: a sphere in the canvas centre, turning, with Radius, Speed and Tint exposed, a sun
// and the studio environment.
SceneDoc defaultScene();

// All of them or none.
EditResult applyOps(const SceneDoc &doc, const QList<SceneOp> &ops, const EditContext &context = {});

} // namespace drift::scenegraph
