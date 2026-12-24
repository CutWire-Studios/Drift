#include "app/editor/WorkspaceStore.h"

#include "core/base/Json.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QSettings>

#include <algorithm>
#include <cmath>

namespace {

constexpr auto kListKey = "ui/workspaces/list";
constexpr auto kActiveKey = "ui/workspaces/active";
constexpr auto kDefaultId = "edit";
constexpr auto kPresetDir = ":/workspaces";

struct PanelType
{
    const char *type;
    const char *label;
};

enum class Group { Panel, Assets, Properties };

const PanelType kPanelTypes[] = {
    {"assets", QT_TRANSLATE_NOOP("WorkspaceStore", "Assets")},
    {"properties", QT_TRANSLATE_NOOP("WorkspaceStore", "Properties")},
    {"preview", QT_TRANSLATE_NOOP("WorkspaceStore", "Preview")},
    {"timeline", QT_TRANSLATE_NOOP("WorkspaceStore", "Timeline")},
    {"audioMixer", QT_TRANSLATE_NOOP("WorkspaceStore", "Audio Mixer")},
    {"sourceViewer", QT_TRANSLATE_NOOP("WorkspaceStore", "Source Viewer")},
    {"sourceLab.bin", QT_TRANSLATE_NOOP("WorkspaceStore", "Sources")},
    {"sourceLab.viewer", QT_TRANSLATE_NOOP("WorkspaceStore", "Source Lab Viewer")},
    {"sourceLab.trim", QT_TRANSLATE_NOOP("WorkspaceStore", "Source Lab Trim")},
    {"sourceLab.ranges", QT_TRANSLATE_NOOP("WorkspaceStore", "Ranges & Markers")},
    {"sourceLab.process", QT_TRANSLATE_NOOP("WorkspaceStore", "Process")},
    {"sourceLab.output", QT_TRANSLATE_NOOP("WorkspaceStore", "Output")},
    {"subtitles", QT_TRANSLATE_NOOP("WorkspaceStore", "Subtitle cues")},
    {"subtitleLane", QT_TRANSLATE_NOOP("WorkspaceStore", "Subtitle lane")},
    {"subtitleText", QT_TRANSLATE_NOOP("WorkspaceStore", "Subtitle text")},
    {"subtitleTiming", QT_TRANSLATE_NOOP("WorkspaceStore", "Subtitle timing")},
    {"undoHistory", QT_TRANSLATE_NOOP("WorkspaceStore", "History")},
    {"agentLog", QT_TRANSLATE_NOOP("WorkspaceStore", "Agent Log")},
    {"agentViews", QT_TRANSLATE_NOOP("WorkspaceStore", "Agent Views")},
    {"audioSheet", QT_TRANSLATE_NOOP("WorkspaceStore", "Audio Sheet")},
    {"recorder", QT_TRANSLATE_NOOP("WorkspaceStore", "Recorder")},
    {"teleprompter", QT_TRANSLATE_NOOP("WorkspaceStore", "Teleprompter")},
    {"denoise", QT_TRANSLATE_NOOP("WorkspaceStore", "Noise Removal")},
    {"voiceIsolation", QT_TRANSLATE_NOOP("WorkspaceStore", "Voice Isolation")},
    {"mediaRepair.files", QT_TRANSLATE_NOOP("WorkspaceStore", "Repair Files")},
    {"mediaRepair.map", QT_TRANSLATE_NOOP("WorkspaceStore", "Block Map")},
    {"mediaRepair.inspector", QT_TRANSLATE_NOOP("WorkspaceStore", "Repair Inspector")},
    {"mediaRepair.report", QT_TRANSLATE_NOOP("WorkspaceStore", "Repair Report")},
    {"mediaRepair.output", QT_TRANSLATE_NOOP("WorkspaceStore", "Repair Output")},
    {"color", QT_TRANSLATE_NOOP("WorkspaceStore", "Color")},
    {"looks", QT_TRANSLATE_NOOP("WorkspaceStore", "Looks")},
    {"scopes", QT_TRANSLATE_NOOP("WorkspaceStore", "Scopes")},
    {"keyframes", QT_TRANSLATE_NOOP("WorkspaceStore", "Keyframes")},
    {"masking", QT_TRANSLATE_NOOP("WorkspaceStore", "Masking")},
    {"tracking", QT_TRANSLATE_NOOP("WorkspaceStore", "Tracking")},
    {"viewport3d", QT_TRANSLATE_NOOP("WorkspaceStore", "3D Viewport")},
    {"outliner3d", QT_TRANSLATE_NOOP("WorkspaceStore", "3D Outliner")},
    {"transform3d", QT_TRANSLATE_NOOP("WorkspaceStore", "3D Transform")},
    {"camera3d", QT_TRANSLATE_NOOP("WorkspaceStore", "Camera")},
    {"view3d", QT_TRANSLATE_NOOP("WorkspaceStore", "View & Lights")},
    {"proceduralEditor", QT_TRANSLATE_NOOP("WorkspaceStore", "3D Scene Code")},
    {"proceduralParams", QT_TRANSLATE_NOOP("WorkspaceStore", "3D Scene Parameters")},
    {"proceduralConsole", QT_TRANSLATE_NOOP("WorkspaceStore", "3D Scene Console")},
    {"sceneGraph", QT_TRANSLATE_NOOP("WorkspaceStore", "3D Scene Graph")},
    {"sceneInspector", QT_TRANSLATE_NOOP("WorkspaceStore", "3D Scene Inspector")},
    {"forgeGraph", QT_TRANSLATE_NOOP("WorkspaceStore", "Forge Graph")},
    {"forgePalette", QT_TRANSLATE_NOOP("WorkspaceStore", "Forge Nodes")},
    {"forgeInspector", QT_TRANSLATE_NOOP("WorkspaceStore", "Forge Inspector")},
    {"audioForgeGraph", QT_TRANSLATE_NOOP("WorkspaceStore", "Audio Forge Graph")},
    {"audioForgePalette", QT_TRANSLATE_NOOP("WorkspaceStore", "Audio Forge Pedals")},
    {"audioForgeInspector", QT_TRANSLATE_NOOP("WorkspaceStore", "Audio Forge Inspector")},
};

// Tab ids and labels mirror AssetsPanel.qml / PropertiesPanel.qml.
const PanelType kAssetTabTypes[] = {
    {"assets.media", QT_TRANSLATE_NOOP("WorkspaceStore", "Media")},
    {"assets.text", QT_TRANSLATE_NOOP("WorkspaceStore", "Text")},
    {"assets.subtitles", QT_TRANSLATE_NOOP("WorkspaceStore", "Subtitles")},
    {"assets.captions", QT_TRANSLATE_NOOP("WorkspaceStore", "Captions")},
    {"assets.speech", QT_TRANSLATE_NOOP("WorkspaceStore", "Speech")},
    {"assets.stickers", QT_TRANSLATE_NOOP("WorkspaceStore", "Stickers")},
    {"assets.shapes", QT_TRANSLATE_NOOP("WorkspaceStore", "Shapes")},
    {"assets.scenes3d", QT_TRANSLATE_NOOP("WorkspaceStore", "3D scenes")},
    {"assets.masks", QT_TRANSLATE_NOOP("WorkspaceStore", "Masks")},
    {"assets.scenes", QT_TRANSLATE_NOOP("WorkspaceStore", "Scenes")},
    {"assets.effects", QT_TRANSLATE_NOOP("WorkspaceStore", "Effects")},
    {"assets.templates", QT_TRANSLATE_NOOP("WorkspaceStore", "Templates")},
    {"assets.transitions", QT_TRANSLATE_NOOP("WorkspaceStore", "Transitions")},
    {"assets.sounds", QT_TRANSLATE_NOOP("WorkspaceStore", "Audio FX")},
};

const PanelType kPropertiesTabTypes[] = {
    {"properties.general", QT_TRANSLATE_NOOP("WorkspaceStore", "General")},
    {"properties.text", QT_TRANSLATE_NOOP("WorkspaceStore", "Text")},
    {"properties.shape", QT_TRANSLATE_NOOP("WorkspaceStore", "Shape")},
    {"properties.vector", QT_TRANSLATE_NOOP("WorkspaceStore", "Motion")},
    {"properties.model3d", QT_TRANSLATE_NOOP("WorkspaceStore", "3D Model")},
    {"properties.pdf", QT_TRANSLATE_NOOP("WorkspaceStore", "PDF")},
    {"properties.subtitles", QT_TRANSLATE_NOOP("WorkspaceStore", "Subtitles")},
    {"properties.captions", QT_TRANSLATE_NOOP("WorkspaceStore", "Captions")},
    {"properties.transform", QT_TRANSLATE_NOOP("WorkspaceStore", "Transform")},
    {"properties.camera", QT_TRANSLATE_NOOP("WorkspaceStore", "Camera")},
    {"properties.light", QT_TRANSLATE_NOOP("WorkspaceStore", "Light")},
    {"properties.environment", QT_TRANSLATE_NOOP("WorkspaceStore", "Environment")},
    {"properties.stabilize", QT_TRANSLATE_NOOP("WorkspaceStore", "Stabilization")},
    {"properties.animation", QT_TRANSLATE_NOOP("WorkspaceStore", "Animation")},
    {"properties.audio", QT_TRANSLATE_NOOP("WorkspaceStore", "Audio")},
    {"properties.speed", QT_TRANSLATE_NOOP("WorkspaceStore", "Speed")},
    {"properties.blending", QT_TRANSLATE_NOOP("WorkspaceStore", "Blending")},
    {"properties.masks", QT_TRANSLATE_NOOP("WorkspaceStore", "Masks")},
    {"properties.effects", QT_TRANSLATE_NOOP("WorkspaceStore", "Effects")},
    {"properties.audioEffects", QT_TRANSLATE_NOOP("WorkspaceStore", "Audio FX")},
    {"properties.transition", QT_TRANSLATE_NOOP("WorkspaceStore", "Transition")},
};

bool isKnownType(const QString &type)
{
    const auto known = [&](const PanelType &p) { return type == QLatin1String(p.type); };
    return std::any_of(std::begin(kPanelTypes), std::end(kPanelTypes), known)
           || std::any_of(std::begin(kAssetTabTypes), std::end(kAssetTabTypes), known)
           || std::any_of(std::begin(kPropertiesTabTypes), std::end(kPropertiesTabTypes), known);
}

std::vector<double> equalSizes(int count)
{
    return std::vector<double>(size_t(count), 1.0 / count);
}

std::vector<double> normalizedSizes(const std::vector<double> &sizes, int count)
{
    if (int(sizes.size()) != count)
        return equalSizes(count);
    double sum = 0;
    for (const double s : sizes) {
        if (!std::isfinite(s) || s <= 0)
            return equalSizes(count);
        sum += s;
    }
    std::vector<double> out;
    for (const double s : sizes)
        out.push_back(s / sum);
    return out;
}

// An empty node holds nothing and should be dropped by its parent.
bool isEmpty(const WorkspaceNode &node)
{
    return !node.split && !node.panels;
}

WorkspaceNode normalizedNode(const WorkspaceNode &node)
{
    if (node.split) {
        const std::vector<WorkspaceNode> raw = node.children.value_or(std::vector<WorkspaceNode>());
        const std::vector<double> rawSizes = node.sizes.value_or(std::vector<double>());
        std::vector<WorkspaceNode> children;
        std::vector<double> keptSizes;
        for (size_t i = 0; i < raw.size(); ++i) {
            WorkspaceNode child = normalizedNode(raw[i]);
            if (isEmpty(child))
                continue;
            children.push_back(std::move(child));
            // A dropped child takes its size with it; if the sizes did not line up to
            // begin with they are replaced below anyway.
            if (rawSizes.size() == raw.size())
                keptSizes.push_back(rawSizes[i]);
        }
        if (children.empty())
            return {};
        if (children.size() == 1)
            return std::move(children.front());
        WorkspaceNode out = node;
        out.sizes = normalizedSizes(keptSizes, int(children.size()));
        out.children = std::move(children);
        out.split = *node.split == QLatin1String("v") ? *node.split : QStringLiteral("h");
        return out;
    }

    std::vector<WorkspacePanel> panels;
    for (const WorkspacePanel &p : node.panels.value_or(std::vector<WorkspacePanel>())) {
        if (!p.type.isEmpty())
            panels.push_back(p);
    }
    if (panels.empty())
        return {};
    WorkspaceNode out = node;
    out.active = std::clamp(node.active.value_or(0), 0, int(panels.size()) - 1);
    out.panels = std::move(panels);
    return out;
}

Workspace normalizedWorkspace(Workspace ws)
{
    for (WorkspaceWindow &window : ws.windows)
        window.root = normalizedNode(window.root.value_or(WorkspaceNode()));
    return ws;
}

WorkspaceWindow *findWindow(Workspace &ws, const QString &windowId)
{
    for (WorkspaceWindow &window : ws.windows) {
        if (window.id == windowId)
            return &window;
    }
    return nullptr;
}

bool setNodeSizes(WorkspaceNode &node, const std::vector<int> &path, size_t depth,
                  const std::vector<double> &sizes)
{
    if (!node.split || !node.children)
        return false;
    std::vector<WorkspaceNode> &children = *node.children;
    if (depth == path.size()) {
        if (sizes.size() != children.size())
            return false;
        node.sizes = normalizedSizes(sizes, int(children.size()));
        return true;
    }
    const int index = path[depth];
    if (index < 0 || index >= int(children.size()))
        return false;
    return setNodeSizes(children[size_t(index)], path, depth + 1, sizes);
}

QString validateNode(const WorkspaceNode &node, QSet<QString> &seen)
{
    if (isEmpty(node))
        return WorkspaceStore::tr("A window has no panels.");

    if (node.split) {
        const std::vector<WorkspaceNode> &children = node.children.value_or(std::vector<WorkspaceNode>());
        if (children.size() < 2)
            return WorkspaceStore::tr("A split needs at least two sections.");
        for (const WorkspaceNode &child : children) {
            const QString err = validateNode(child, seen);
            if (!err.isEmpty())
                return err;
        }
        return {};
    }

    const std::vector<WorkspacePanel> &panels = *node.panels;
    if (panels.empty())
        return WorkspaceStore::tr("A section needs at least one panel.");
    const int active = node.active.value_or(0);
    if (active < 0 || active >= int(panels.size()))
        return WorkspaceStore::tr("A section's active tab is out of range.");
    for (const WorkspacePanel &p : panels) {
        if (!isKnownType(p.type))
            return WorkspaceStore::tr("Unknown panel type \"%1\".").arg(p.type);
        if (seen.contains(p.type))
            return WorkspaceStore::tr("The \"%1\" panel is used more than once.").arg(p.type);
        seen.insert(p.type);
    }
    return {};
}

QString validateWorkspace(const Workspace &ws)
{
    if (ws.windows.empty())
        return WorkspaceStore::tr("A workspace needs at least one window.");
    if (ws.windows.front().id != QLatin1String("main"))
        return WorkspaceStore::tr("The first window must be the main window.");
    QSet<QString> seen;
    for (const WorkspaceWindow &w : ws.windows) {
        const QString err = validateNode(w.root.value_or(WorkspaceNode()), seen);
        if (!err.isEmpty())
            return err;
    }
    return {};
}

bool containsPanel(const WorkspaceNode &node, const QString &type)
{
    for (const WorkspaceNode &child : node.children.value_or(std::vector<WorkspaceNode>())) {
        if (containsPanel(child, type))
            return true;
    }
    for (const WorkspacePanel &panel : node.panels.value_or(std::vector<WorkspacePanel>())) {
        if (panel.type == type)
            return true;
    }
    return false;
}

bool workspaceHasPanel(const Workspace *ws, const QString &type)
{
    if (!ws)
        return false;
    for (const WorkspaceWindow &window : ws->windows) {
        if (containsPanel(window.root.value_or(WorkspaceNode()), type))
            return true;
    }
    return false;
}

QVariantMap toVariant(const Workspace &ws)
{
    return QJsonDocument::fromJson(drift::json::write(ws)).object().toVariantMap();
}

Expected<Workspace> fromVariant(const QVariantMap &map)
{
    return drift::json::readTolerant<Workspace>(
        QJsonDocument(QJsonObject::fromVariantMap(map)).toJson(QJsonDocument::Compact));
}

} // namespace

WorkspaceStore::WorkspaceStore(QObject *parent)
    : QObject(parent)
{
    loadPresets();
    if (!QSettings().contains(QLatin1String(kListKey)))
        migrateOldFractions();
    loadUser();
    migrateCutTrim();
    migrateSourceLabBin();
    migrateSceneGraph();
    m_activeId = QSettings().value(QLatin1String(kActiveKey), QLatin1String(kDefaultId)).toString();
    fixActive();
}

void WorkspaceStore::loadPresets()
{
    std::vector<Workspace> loaded;
    const QStringList files = QDir(QLatin1String(kPresetDir)).entryList({QStringLiteral("*.json")});
    for (const QString &name : files) {
        QFile file(QLatin1String(kPresetDir) + QLatin1Char('/') + name);
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const auto parsed = drift::json::readTolerant<Workspace>(file.readAll());
        if (!parsed) {
            qWarning().noquote() << "Could not read workspace preset" << name << ":" << parsed.error();
            continue;
        }
        Workspace ws = normalizedWorkspace(*parsed);
        if (ws.id.isEmpty() || !validateWorkspace(ws).isEmpty())
            continue;
        ws.builtin = true;
        loaded.push_back(std::move(ws));
    }
    std::sort(loaded.begin(), loaded.end(), [](const Workspace &a, const Workspace &b) {
        const int oa = a.order.value_or(0);
        const int ob = b.order.value_or(0);
        return oa != ob ? oa < ob : a.id < b.id;
    });
    for (const Workspace &ws : loaded) {
        m_presets.insert(ws.id, ws);
        m_presetOrder << ws.id;
    }
}

void WorkspaceStore::loadUser()
{
    m_user.clear();
    const QByteArray raw = QSettings().value(QLatin1String(kListKey)).toString().toUtf8();
    if (raw.isEmpty())
        return;
    const auto parsed = drift::json::readTolerant<std::vector<Workspace>>(raw);
    if (!parsed) {
        qWarning().noquote() << "Could not read saved workspaces:" << parsed.error();
        return;
    }
    QSet<QString> ids;
    for (const Workspace &saved : *parsed) {
        Workspace ws = normalizedWorkspace(saved);
        if (ws.id.isEmpty() || ids.contains(ws.id) || !validateWorkspace(ws).isEmpty())
            continue;
        ids.insert(ws.id);
        ws.builtin = m_presets.contains(ws.id);
        m_user.push_back(std::move(ws));
    }
}

void WorkspaceStore::persist() const
{
    QSettings().setValue(QLatin1String(kListKey), QString::fromUtf8(drift::json::write(m_user)));
}

// cut-trim was renamed to source-lab. Its user overrides would otherwise linger as orphan
// workspaces, and a saved active id would point at nothing.
void WorkspaceStore::migrateCutTrim()
{
    QSettings settings;
    const QString flag = QStringLiteral("ui/workspaces/migratedSourceLab");
    if (settings.value(flag).toBool())
        return;
    settings.setValue(flag, true);

    const QString oldId = QStringLiteral("cut-trim");
    const auto end = std::remove_if(m_user.begin(), m_user.end(), [&](const Workspace &w) { return w.id == oldId; });
    if (end != m_user.end()) {
        m_user.erase(end, m_user.end());
        persist();
    }
    if (settings.value(QLatin1String(kActiveKey)).toString() == oldId)
        settings.setValue(QLatin1String(kActiveKey), QStringLiteral("source-lab"));
}

// Source Lab used the generic media bin until it got its own sourceLab.bin panel; a saved
// override of the preset would keep the old panel.
void WorkspaceStore::migrateSourceLabBin()
{
    QSettings settings;
    const QString flag = QStringLiteral("ui/workspaces/migratedSourceLabBin");
    if (settings.value(flag).toBool())
        return;
    settings.setValue(flag, true);

    const QString id = QStringLiteral("source-lab");
    const auto end = std::remove_if(m_user.begin(), m_user.end(), [&](const Workspace &w) { return w.id == id; });
    if (end != m_user.end()) {
        m_user.erase(end, m_user.end());
        persist();
    }
}

// The scene maker got the scene graph; a saved override of the preset would keep the layout without it.
void WorkspaceStore::migrateSceneGraph()
{
    QSettings settings;
    const QString flag = QStringLiteral("ui/workspaces/migratedSceneGraph");
    if (settings.value(flag).toBool())
        return;
    settings.setValue(flag, true);

    const QString id = QStringLiteral("procedural");
    const auto end = std::remove_if(m_user.begin(), m_user.end(), [&](const Workspace &w) { return w.id == id; });
    if (end != m_user.end()) {
        m_user.erase(end, m_user.end());
        persist();
    }
}

void WorkspaceStore::migrateOldFractions()
{
    QSettings settings;
    const auto read = [&](const QString &key) {
        bool ok = false;
        const double v = settings.value(QStringLiteral("ui/layout/") + key).toDouble(&ok);
        return ok && v > 0 && v < 1 ? v : 0.0;
    };

    std::vector<Workspace> overrides;
    const auto migrate = [&](const QString &layout, const QString &id, bool portrait) {
        const double assets = read(layout + QStringLiteral("/assets"));
        const double properties = read(layout + QStringLiteral("/properties"));
        const double editorRow = read(layout + QStringLiteral("/editorRow"));
        const double preview = portrait ? read(layout + QStringLiteral("/preview")) : 0.0;
        if (assets == 0 && properties == 0 && editorRow == 0 && preview == 0)
            return;
        if (!m_presets.contains(id))
            return;

        Workspace ws = m_presets.value(id);
        WorkspaceNode root = ws.windows.front().root.value_or(WorkspaceNode());
        // Both layouts have the vertical split holding the editor row and timeline:
        // at the root in landscape, one level down in the portrait editing stack.
        const std::vector<int> stackPath = portrait ? std::vector<int>{0} : std::vector<int>{};
        const std::vector<int> rowPath = portrait ? std::vector<int>{0, 0} : std::vector<int>{0};

        if (editorRow > 0)
            setNodeSizes(root, stackPath, 0, {editorRow, 1 - editorRow});
        if (portrait) {
            if (preview > 0)
                setNodeSizes(root, {}, 0, {1 - preview, preview});
            if (assets > 0 && properties > 0)
                setNodeSizes(root, rowPath, 0, {assets, properties});
        } else {
            const double a = assets > 0 ? assets : 0.25;
            const double p = properties > 0 ? properties : 0.25;
            if (a + p < 0.9)
                setNodeSizes(root, rowPath, 0, {a, 1 - a - p, p});
        }

        WorkspaceWindow window = ws.windows.front();
        window.root = root;
        ws.windows = {window};
        ws.modified = true;
        overrides.push_back(std::move(ws));
    };
    migrate(QStringLiteral("landscape"), QStringLiteral("edit"), false);
    migrate(QStringLiteral("portrait"), QStringLiteral("edit-portrait"), true);

    settings.setValue(QLatin1String(kListKey), QString::fromUtf8(drift::json::write(overrides)));
}

void WorkspaceStore::fixActive()
{
    if (!exists(m_activeId))
        m_activeId = QLatin1String(kDefaultId);
}

bool WorkspaceStore::exists(const QString &id) const
{
    return m_presets.contains(id) || userIndex(id) >= 0;
}

int WorkspaceStore::userIndex(const QString &id) const
{
    for (size_t i = 0; i < m_user.size(); ++i) {
        if (m_user[i].id == id)
            return int(i);
    }
    return -1;
}

const Workspace *WorkspaceStore::effective(const QString &id) const
{
    const int i = userIndex(id);
    if (i >= 0)
        return &m_user[size_t(i)];
    const auto preset = m_presets.constFind(id);
    return preset == m_presets.constEnd() ? nullptr : &*preset;
}

QString WorkspaceStore::newId() const
{
    for (int n = 1;; ++n) {
        const QString id = QStringLiteral("custom-%1").arg(n);
        if (!exists(id))
            return id;
    }
}

void WorkspaceStore::store(const Workspace &ws)
{
    const int i = userIndex(ws.id);
    if (i >= 0)
        m_user[size_t(i)] = ws;
    else
        m_user.push_back(ws);
    persist();
}

QVariantList WorkspaceStore::workspaces() const
{
    QVariantList out;
    for (const QString &id : m_presetOrder)
        out << toVariant(*effective(id));
    for (const Workspace &ws : m_user) {
        if (!m_presets.contains(ws.id))
            out << toVariant(ws);
    }
    return out;
}

void WorkspaceStore::setActiveId(const QString &id)
{
    if (id == m_activeId || !exists(id))
        return;
    m_activeId = id;
    QSettings().setValue(QLatin1String(kActiveKey), id);
    emit activeIdChanged();
}

QVariantList WorkspaceStore::panelTypes() const
{
    QVariantList out;
    const auto add = [&](const PanelType &p, Group group) {
        const QString label = tr(p.label);
        QVariantMap entry{{QStringLiteral("type"), QLatin1String(p.type)},
                          {QStringLiteral("label"), label}};
        switch (group) {
        case Group::Panel:
            entry[QStringLiteral("group")] = QStringLiteral("panel");
            entry[QStringLiteral("fullLabel")] = label;
            break;
        case Group::Assets:
            entry[QStringLiteral("group")] = QStringLiteral("assets");
            entry[QStringLiteral("tab")] = QString::fromLatin1(p.type).mid(7);
            entry[QStringLiteral("fullLabel")] = tr("%1 · Library").arg(label);
            break;
        case Group::Properties:
            entry[QStringLiteral("group")] = QStringLiteral("properties");
            entry[QStringLiteral("tab")] = QString::fromLatin1(p.type).mid(11);
            entry[QStringLiteral("fullLabel")] = tr("%1 · Inspector").arg(label);
            break;
        }
        out << entry;
    };
    for (const PanelType &p : kPanelTypes)
        add(p, Group::Panel);
    for (const PanelType &p : kAssetTabTypes)
        add(p, Group::Assets);
    for (const PanelType &p : kPropertiesTabTypes)
        add(p, Group::Properties);
    return out;
}

QVariantMap WorkspaceStore::workspace(const QString &id) const
{
    const Workspace *ws = effective(id);
    return ws ? toVariant(*ws) : QVariantMap();
}

QString WorkspaceStore::workspaceWithPanel(const QString &type) const
{
    if (workspaceHasPanel(effective(m_activeId), type))
        return m_activeId;
    for (const QString &id : m_presetOrder) {
        if (workspaceHasPanel(effective(id), type))
            return id;
    }
    for (const Workspace &ws : m_user) {
        if (workspaceHasPanel(&ws, type))
            return ws.id;
    }
    return {};
}

QString WorkspaceStore::validate(const QVariantMap &ws) const
{
    const auto parsed = fromVariant(ws);
    if (!parsed)
        return tr("The workspace could not be read.");
    return validateWorkspace(*parsed);
}

QString WorkspaceStore::saveWorkspace(const QVariantMap &input)
{
    const auto parsed = fromVariant(input);
    if (!parsed)
        return tr("The workspace could not be read.");
    Workspace ws = normalizedWorkspace(*parsed);
    const QString err = validateWorkspace(ws);
    if (!err.isEmpty())
        return err;

    if (ws.id.isEmpty())
        ws.id = newId();
    if (ws.name.trimmed().isEmpty())
        ws.name = tr("Workspace");

    const auto preset = m_presets.constFind(ws.id);
    if (preset != m_presets.constEnd()) {
        ws.builtin = true;
        ws.modified = true;
        ws.order = preset->order;
        ws.portraitAlternative = preset->portraitAlternative;
    } else {
        ws.builtin = false;
        ws.modified.reset();
        ws.order.reset();
    }

    store(ws);
    emit workspacesChanged();
    if (ws.id == m_activeId)
        emit activeWorkspaceEdited();
    return {};
}

QString WorkspaceStore::duplicate(const QString &id)
{
    const Workspace *source = effective(id);
    if (!source)
        return {};
    Workspace ws = *source;
    const QString copy = newId();
    ws.id = copy;
    ws.name = tr("%1 copy").arg(ws.name);
    ws.builtin = false;
    ws.modified.reset();
    ws.order.reset();
    ws.portraitAlternative.reset();
    store(ws);
    emit workspacesChanged();
    return copy;
}

bool WorkspaceStore::remove(const QString &id)
{
    const int i = userIndex(id);
    if (i < 0 || m_presets.contains(id))
        return false;
    m_user.erase(m_user.begin() + i);
    persist();
    if (id == m_activeId) {
        m_activeId = QLatin1String(kDefaultId);
        QSettings().setValue(QLatin1String(kActiveKey), m_activeId);
        emit activeIdChanged();
    }
    emit workspacesChanged();
    return true;
}

void WorkspaceStore::resetPreset(const QString &id)
{
    const int i = userIndex(id);
    if (i < 0 || !m_presets.contains(id))
        return;
    m_user.erase(m_user.begin() + i);
    persist();
    emit workspacesChanged();
    if (id == m_activeId)
        emit activeWorkspaceEdited();
}

void WorkspaceStore::rename(const QString &id, const QString &name)
{
    const Workspace *source = effective(id);
    if (!source || name.trimmed().isEmpty())
        return;
    Workspace ws = *source;
    ws.name = name.trimmed();
    if (m_presets.contains(id))
        ws.modified = true;
    store(ws);
    emit workspacesChanged();
}

bool WorkspaceStore::editQuietly(const QString &id, const std::function<bool(Workspace &)> &edit)
{
    const Workspace *source = effective(id);
    if (!source)
        return false;
    Workspace ws = *source;
    if (!edit(ws))
        return false;
    if (m_presets.contains(id))
        ws.modified = true;
    store(ws);
    return true;
}

void WorkspaceStore::setSizes(const QString &id, const QString &windowId,
                              const QVariantList &nodePath, const QVariantList &sizes)
{
    std::vector<int> path;
    for (const QVariant &v : nodePath)
        path.push_back(v.toInt());
    std::vector<double> fractions;
    for (const QVariant &v : sizes)
        fractions.push_back(v.toDouble());
    editQuietly(id, [&](Workspace &ws) {
        WorkspaceWindow *window = findWindow(ws, windowId);
        if (!window)
            return false;
        WorkspaceNode root = window->root.value_or(WorkspaceNode());
        if (!setNodeSizes(root, path, 0, fractions))
            return false;
        window->root = std::move(root);
        return true;
    });
}

void WorkspaceStore::setWindowGeometry(const QString &id, const QString &windowId,
                                       const QRect &geometry, const QString &screenName)
{
    editQuietly(id, [&](Workspace &ws) {
        WorkspaceWindow *window = findWindow(ws, windowId);
        if (!window)
            return false;
        window->geometry = std::vector<double>{double(geometry.x()), double(geometry.y()),
                                               double(geometry.width()), double(geometry.height())};
        window->screen = screenName;
        return true;
    });
}

#include "moc_WorkspaceStore.cpp"
