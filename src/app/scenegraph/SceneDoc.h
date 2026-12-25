#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariant>

#include <optional>

// scene.json: the node graph a 3D scene's main.lua is generated from. The file may come from someone
// else's machine, so parseScene() trusts nothing in it.
namespace drift::scenegraph {

inline constexpr int kSceneFormat = 1;
inline constexpr int kSceneGenerator = 1;

inline constexpr qsizetype kMaxSceneBytes = 1024 * 1024;
inline constexpr int kMaxNodes = 512;
inline constexpr int kMaxLinks = 2048;
inline constexpr int kMaxExposed = 64;
inline constexpr int kMaxListLinks = 64;
inline constexpr int kMaxLightLinks = 32; // the evaluator's kMaxLights
inline constexpr int kMaxScriptBytes = 64 * 1024;
inline constexpr int kMaxScriptInputs = 16;
inline constexpr int kMaxScriptOutputs = 8;
inline constexpr int kMaxTextLength = 80; // of a title, label or group
inline constexpr double kMaxPosition = 1e6;

struct SceneNode
{
    QString id;
    QString type;
    QString title;
    double x = 0.0;
    double y = 0.0;
    QVariantMap inputs;  // values that differ from the default, kept while a wire is connected
    QVariantMap options; // as they were set
    QVariantMap extra;   // keys this version does not know, written back unchanged

    bool operator==(const SceneNode &) const = default;
};

struct SceneLink
{
    QString fromNode;
    QString fromSocket;
    QString toNode;
    QString toSocket;

    QString from() const { return fromNode + QLatin1Char('.') + fromSocket; }
    QString to() const { return toNode + QLatin1Char('.') + toSocket; }
    bool operator==(const SceneLink &) const = default;
};

struct ExposedInput
{
    QString key; // the manifest parameter; a whole vec3 becomes <key>_x, <key>_y and <key>_z
    QString node;
    QString input;
    QString component; // "x", "y" or "z" for one number of a vec3
    QString label;
    QString group;
    std::optional<double> min; // unset for colours and switches
    std::optional<double> max;
    std::optional<double> step;
    QVariantMap extra;

    bool operator==(const ExposedInput &) const = default;
};

// Nodes are ordered by id and links by target; links into one input keep their order, which is the
// input's order. Every function here that returns a SceneDoc returns it in that order.
struct SceneDoc
{
    QList<SceneNode> nodes;
    QList<SceneLink> links;
    QList<ExposedInput> exposed;
    QString luaSha256; // luaHash() of main.lua as it was last written
    int generator = kSceneGenerator;
    QVariantMap extra;

    const SceneNode *node(const QString &id) const;
    SceneNode *node(const QString &id);
    bool operator==(const SceneDoc &) const = default;
};

struct ParseResult
{
    SceneDoc doc;
    QString code; // empty on success, else "newer_format", "limit" or "invalid"
    QString message;

    bool ok() const { return code.isEmpty(); }
};

ParseResult parseScene(const QByteArray &json);
QByteArray writeScene(const SceneDoc &doc);

// Only an Output, named "out".
SceneDoc emptyScene();
void sortScene(SceneDoc &doc);

// SHA-256 in hex with CRLF read as LF, so that a git checkout on Windows is not an edit.
QString luaHash(const QByteArray &lua);

// Node ids and parameter keys are written into Lua as bare names, so they cannot be keywords. A socket
// id can (the "end" of a line); those of a Script follow the rule of node ids.
bool isLuaKeyword(const QString &name);
bool isValidNodeId(const QString &id);
bool isValidSocketId(const QString &id);
// Also false for the names the renderer binds itself, since a parameter is a uniform too.
bool isValidParameterKey(const QString &key);

// Without control characters and the invisible ones that reorder text; titles go into Lua comments.
QString cleanText(const QString &text);
qsizetype textLength(const QString &text); // in code points

// The manifest parameters an entry makes: three for a whole vec3, else its key.
QStringList parameterKeys(const SceneDoc &doc, const ExposedInput &exposed);

// The shortest form that reads back the same, whatever the locale. Whole numbers have no exponent.
QString formatNumber(double value);

} // namespace drift::scenegraph
