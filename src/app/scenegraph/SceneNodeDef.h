#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariant>

#include <limits>

namespace drift::scenegraph {

class EmitContext;

enum class SocketType { Geometry, Points, Clones, Field, Material, Light, Environment, Camera, Number, Vec3, Color, Bool };

// Values are a double, a bool, a "#rrggbb" string for a colour and a list of three doubles for a
// vec3. Socket types that only take a wire have no value.
struct SocketDef
{
    QString id;
    QString label; // English, marked for the "SceneGraph" translation context
    SocketType type = SocketType::Number;
    QVariant def;
    // The hard range holds for typed values. The soft one sets the slider and the range an exposed
    // parameter starts with.
    double min = -std::numeric_limits<double>::infinity();
    double max = std::numeric_limits<double>::infinity();
    double softMin = 0.0;
    double softMax = 1.0;
    double step = 0.01;
    bool integer = false;
    bool list = false;
    bool required = false; // unconnected, it is a warning and the node gives nothing
    QString unit;
};

// Model and Image are names of package files; Sockets is a Script node's own socket list. Text may have
// several lines; Font is a font family name.
enum class OptionKind { Choice, Toggle, Model, Image, Code, Sockets, Text, Font, Number };

struct OptionChoice
{
    QVariant value;
    QString label;
};

struct OptionDef
{
    QString id;
    QString label;
    OptionKind kind = OptionKind::Choice;
    QVariant def;
    QList<OptionChoice> choices;
    double min = 0.0; // of a Number, with the step of its control
    double max = 0.0;
    double step = 1.0;
};

struct NodeDef
{
    QString type;
    QString label;
    QString category; // "values", "geometry", "clones", "materials", "scene" or "script"
    QString description;
    QString accent; // a key of the theme's nodeDelegate.accent
    QStringList keywords;
    QList<SocketDef> inputs;
    QList<SocketDef> outputs;
    QList<OptionDef> options;
    void (*emitLua)(EmitContext &) = nullptr; // not `emit`, which Qt defines as a macro

    const OptionDef *option(const QString &id) const
    {
        for (const OptionDef &o : options)
            if (o.id == id)
                return &o;
        return nullptr;
    }
};

} // namespace drift::scenegraph
