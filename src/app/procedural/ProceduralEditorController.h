#pragma once

#include "app/procedural/ProceduralAuthoringService.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QObject>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <optional>

class AppController;

// One line of the Apply / Check output: level is "error", "warning", "log", "shader" or "info".
struct ProceduralConsoleLine
{
    Q_GADGET
    Q_PROPERTY(QString level MEMBER level FINAL)
    Q_PROPERTY(QString text MEMBER text FINAL)
public:
    QString level;
    QString text;
    bool operator==(const ProceduralConsoleLine &) const = default;
};

struct ProceduralLiveShader
{
    Q_GADGET
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QString log MEMBER log FINAL)
public:
    QString name;
    bool ok = false;
    QString log;
    bool operator==(const ProceduralLiveShader &) const = default;
};

// The last evaluation of a clip; `known` is false when the clip has no report.
struct ProceduralLiveReport
{
    Q_GADGET
    Q_PROPERTY(bool known MEMBER known FINAL)
    Q_PROPERTY(QString packageId MEMBER packageId FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QStringList errors MEMBER errors FINAL)
    Q_PROPERTY(QStringList log MEMBER log FINAL)
    Q_PROPERTY(qulonglong serial MEMBER serial FINAL)
    Q_PROPERTY(QList<ProceduralLiveShader> shaders MEMBER shaders FINAL)
public:
    bool known = false;
    QString packageId;
    QString error;
    QStringList errors;
    QStringList log;
    qulonglong serial = 0;
    QList<ProceduralLiveShader> shaders;
    bool operator==(const ProceduralLiveReport &) const = default;
};

struct ProceduralAssetRow
{
    Q_GADGET
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(double size MEMBER size FINAL)
public:
    QString name;
    double size = 0; // bytes
    bool operator==(const ProceduralAssetRow &) const = default;
};

// Backend of the Procedural workspace (code editor, console), reached from QML as ProceduralEditor.
// One package is open at a time; the drafts live here so they survive panels being destroyed and
// recreated. Everything goes through ProceduralAuthoringService, so what Apply does is what the
// MCP tools do.
class ProceduralEditorController : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QString packageId READ packageId NOTIFY packageChanged FINAL)
    Q_PROPERTY(QString packageName READ packageName NOTIFY packageChanged FINAL)
    // Bundled and addon packages open for reading only; Duplicate makes an editable copy.
    Q_PROPERTY(bool readOnly READ readOnly NOTIFY packageChanged FINAL)
    // The scene graph writes the package's main.lua and its parameters, so they cannot be edited here.
    Q_PROPERTY(bool graphScene READ graphScene NOTIFY packageChanged FINAL)
    Q_PROPERTY(bool dirty READ dirty NOTIFY dirtyChanged FINAL)
    // procedural.json, main.lua, then the shaders and .glsl files by name. Not scene.json, which is
    // kept among the drafts only so that a duplicate has it.
    Q_PROPERTY(QStringList fileNames READ fileNames NOTIFY packageChanged FINAL)
    // The package's images and models. They are written at once, not drafted.
    Q_PROPERTY(QList<ProceduralAssetRow> assets READ assets NOTIFY assetsChanged FINAL)
    // Output of the last Apply / Check.
    Q_PROPERTY(QList<ProceduralConsoleLine> consoleLines READ consoleLines NOTIFY consoleChanged FINAL)

public:
    explicit ProceduralEditorController(AppController *app, QObject *parent = nullptr);

    QString packageId() const { return m_id; }
    QString packageName() const { return m_name; }
    bool readOnly() const { return !m_id.isEmpty() && !m_user; }
    bool graphScene() const { return m_graph; }
    bool dirty() const;
    QStringList fileNames() const;
    QList<ProceduralAssetRow> assets() const { return m_assets; }
    QList<ProceduralConsoleLine> consoleLines() const { return m_console; }

    // Loads a package's source into the drafts; false (and a console line) when it cannot be read.
    Q_INVOKABLE bool open(const QString &id);
    // Selects the procedural clip and opens its package, keeping unapplied edits of another one.
    // False (with a message) when there is nothing to show in the scene maker.
    Q_INVOKABLE bool editScene(int track, int clip);
    Q_INVOKABLE void close();
    Q_INVOKABLE QString text(const QString &file) const;
    Q_INVOKABLE void setText(const QString &file, const QString &text);
    Q_INVOKABLE QString languageFor(const QString &file) const;
    // Drops the edits and reloads the package from disk.
    Q_INVOKABLE void revert();
    // Writes the drafts through ProceduralAuthoringService::update, reloads the catalog and refreshes the preview.
    Q_INVOKABLE bool apply();
    // Copies the open package, as last applied, to the user's library. Returns "ok", or why not:
    // "exists" when the library has another version of it and `overwrite` is false.
    Q_INVOKABLE QString saveToLibrary(bool overwrite = false);
    // The same validation without installing anything.
    Q_INVOKABLE bool check();
    // Copies the open package to a new user.<slug> and opens the copy; returns its id, or empty.
    Q_INVOKABLE QString duplicate();
    // A minimal valid package (one sphere, one shader pair); returns its id, or empty.
    Q_INVOKABLE QString createNew(const QString &name);
    // Adds <name>.vert and <name>.frag drafts; they are written on Apply.
    Q_INVOKABLE bool addShaderPair(const QString &name);
    // Adds a <name>.glsl draft for shaders to #include.
    Q_INVOKABLE bool addIncludeFile(const QString &name);
    // Copy an image or .glb into the package, or delete one. Unapplied text edits are kept.
    Q_INVOKABLE bool importAsset(const QUrl &url);
    Q_INVOKABLE bool removeAsset(const QString &name);
    Q_INVOKABLE void clearConsole();
    Q_INVOKABLE ProceduralLiveReport live(const QString &clipId) const;

signals:
    void packageChanged();
    void dirtyChanged();
    void assetsChanged();
    void consoleChanged();
    // The catalog was rewritten; package lists should be fetched again.
    void catalogChanged();
    // Apply or Create succeeded.
    void applied(const QString &id);

private:
    void report(const QString &title, const drift::ProceduralAuthoringService::Result &result);
    bool loadSource(const QString &id);
    // Has the open scene graph write its edits, and takes over what it makes of this package. False when
    // it could not write them.
    bool syncGraph();
    void setAssets(const QList<drift::ProceduralAssetFile> &files);
    bool writeAssets(const QString &title, const QMap<QString, QString> &add, const QStringList &remove);
    bool validNewName(const QString &name, const QString &suffix);
    std::optional<QJsonObject> draftManifest(bool *ok);
    void log(const QString &level, const QString &text);
    void afterCatalogChange();
    QSize canvas() const;

    AppController *m_app = nullptr;
    QString m_id;
    QString m_name;
    bool m_user = false;
    bool m_graph = false;
    QMap<QString, QString> m_original;
    QMap<QString, QString> m_drafts;
    QList<ProceduralAssetRow> m_assets;
    QList<ProceduralConsoleLine> m_console;
};
