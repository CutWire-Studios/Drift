#include "app/scenegraph/SceneGraphSession.h"

#include "app/editor/AppController.h"
#include "app/editor/ProjectFileController.h"
#include "app/scenegraph/SceneGraphService.h"
#include "app/scenegraph/SceneRegistry.h"
#include "core/edit/TimelineOps.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/packages/procedurals/ProceduralPackageStore.h"
#include "engine/packages/procedurals/ProceduralSceneFile.h"
#include "engine/packages/procedurals/ProceduralTrust.h"
#include "engine/procedural/ProceduralDiagnostics.h"
#include "engine/procedural/ProceduralSceneCache.h"
#include "engine/render3d/procedural/ProceduralClipRenderer.h"
#include "playback/PlaybackEngine.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMutex>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QSet>
#include <QUndoCommand>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <functional>

namespace drift::scenegraph {

// All a worker needs, by value.
struct EvaluationJob
{
    QString dir;
    bool inProject = false;
    ProceduralPackageLoader::Overrides overrides;
    QMap<QString, QVariant> parameters;
    TimeUs sourceTimeUs = 0;
    int frameRate = 30;
    QSizeF projectSize;
    SceneCamera3d camera;
    int seed = 0;
};

struct EvaluationOutcome
{
    ProceduralPackage package;
    std::shared_ptr<const ProceduralScene> scene; // null when it was not run
    QString packageError;
    bool withheld = false; // what is on disk now may not run on this device
};

namespace {

constexpr int kCompileIntervalMs = 33;
constexpr int kWriteDelayMs = 700;
constexpr int kBurstMs = 400;
constexpr int kUndoLimit = 300;

const std::array<QString, 3> &vectorParts()
{
    static const std::array<QString, 3> parts{QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("z")};
    return parts;
}

QByteArray readAll(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QByteArray bytes = file.readAll();
    return bytes.isNull() ? QByteArray("") : bytes;
}

// Whether what a project's package holds on disk now may run on this device. The catalog decided that
// for what it read, but an edit brings only the manifest and the script: the shaders and assets come from
// disk each time, and may have changed since. Fails when the files are no package. Any thread.
Expected<bool> filesAccepted(const QString &dir)
{
    QString error;
    const ProceduralPackage package = ProceduralPackageStore::loadProjectPackage(dir, &error);
    if (!package.valid)
        return std::unexpected(error);
    // The content hash reads every asset, which is too much for each step of a drag. The source hash has
    // their sizes and times instead.
    const QByteArray scene = readAll(QDir(dir).filePath(ProceduralSceneFile::fileName()));
    const QString files = package.sourceHash
                          + QString::fromLatin1(QCryptographicHash::hash(scene, QCryptographicHash::Sha256).toHex());
    static QMutex mutex;
    static QString lastAccepted;
    {
        QMutexLocker lock(&mutex);
        if (files == lastAccepted)
            return true;
    }
    if (!ProceduralTrust::isTrusted(ProceduralPackageStore::loadProjectPackage(dir, nullptr, {}, /*hashContent=*/true).contentHash))
        return false;
    QMutexLocker lock(&mutex);
    lastAccepted = files;
    return true;
}

QString withheldMessage()
{
    return SceneGraphSession::tr("The code of this 3D scene came with the project, or was changed outside Drift, and has "
                                 "not been allowed to run");
}

std::shared_ptr<EvaluationOutcome> evaluateJob(const EvaluationJob &job)
{
    auto out = std::make_shared<EvaluationOutcome>();
    out->package = ProceduralPackageStore::loadProjectPackage(job.dir, &out->packageError, job.overrides);
    if (!out->package.valid)
        return out;
    if (job.inProject) {
        const auto accepted = filesAccepted(job.dir);
        if (!accepted) {
            out->packageError = accepted.error();
            return out;
        }
        if (!*accepted) {
            out->withheld = true;
            return out;
        }
    }
    // The compositor's request for the same clip and frame has the same key, so it finds this scene.
    out->scene = ProceduralSceneCache::shared().evaluate(
        procedural3d::makeEvalRequest(out->package, job.parameters, job.sourceTimeUs, job.frameRate, job.projectSize,
                                      job.camera, job.seed, false));
    return out;
}

struct Verdict
{
    bool runs = false;
    QList<NodeError> errors;
    QList<NodeError> warnings;
};

Verdict judge(const EvaluationOutcome &outcome, const CompileResult &compiled)
{
    Verdict out;
    if (outcome.withheld) {
        out.errors.append({{}, {}, QStringLiteral("untrusted_scene_code"), withheldMessage()});
        return out;
    }
    if (!outcome.scene) {
        out.errors.append({{}, {}, QStringLiteral("script"), outcome.packageError});
        return out;
    }
    for (const std::string &error : outcome.scene->errors)
        out.errors.append(locateError(compiled, QString::fromStdString(error)));
    // A slow scene is not a wrong one: an export has more time.
    const auto slow = [](const NodeError &e) { return e.code == QLatin1String("deadline"); };
    if (!out.errors.isEmpty() && std::all_of(out.errors.cbegin(), out.errors.cend(), slow))
        out.warnings = std::exchange(out.errors, {});
    out.runs = out.errors.isEmpty();

    // The helpers of a scene with clones print these (SceneEmit's `clones_warn`), once for each part.
    static const QRegularExpression notice(QStringLiteral("^warning: \\[([A-Za-z0-9_]+)\\] (.+)$"));
    QSet<QString> seen;
    for (const std::string &line : outcome.scene->log) {
        const QString text = QString::fromStdString(line);
        const QRegularExpressionMatch match = notice.match(text);
        if (match.hasMatch() && !seen.contains(text)) {
            seen.insert(text);
            out.warnings.append({match.captured(1), {}, QStringLiteral("clones"), match.captured(2)});
        }
    }
    return out;
}

QByteArray json(const QJsonValue &value)
{
    return QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact);
}

// The manifest with these lists. Everything else in it is the author's and stays, and when the lists are
// the same the bytes do too.
QByteArray withLists(const QByteArray &manifest, const QJsonValue &parameters, const QJsonValue &texts)
{
    const QString kParameters = QStringLiteral("parameters");
    const QString kTexts = QStringLiteral("texts");
    QJsonObject root = QJsonDocument::fromJson(manifest).object();
    if (json(root.value(kParameters)) == json(parameters) && root.value(kTexts).toObject() == texts.toObject())
        return manifest;
    root.insert(kParameters, parameters.toArray());
    if (texts.toObject().isEmpty())
        root.remove(kTexts);
    else
        root.insert(kTexts, texts);
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

QJsonObject jsonObject(const QByteArray &bytes)
{
    return QJsonDocument::fromJson(bytes).object();
}

const Clip *clipOnTimeline(const Project &project, const QString &clipId, int *trackIndex = nullptr,
                           int *clipIndex = nullptr)
{
    if (clipId.isEmpty())
        return nullptr;
    for (int t = 0; t < project.tracks().size(); ++t) {
        const QList<Clip> &clips = project.tracks().at(t).clips;
        for (int c = 0; c < clips.size(); ++c) {
            if (clips.at(c).id != clipId)
                continue;
            if (trackIndex)
                *trackIndex = t;
            if (clipIndex)
                *clipIndex = c;
            return &clips.at(c);
        }
    }
    return nullptr;
}

template<typename Fn>
void forEachSceneClip(const Project &project, const QString &packageId, Fn &&fn)
{
    project.forEachTrackList([&](const QList<Track> &tracks) {
        for (const Track &track : tracks) {
            for (const Clip &clip : track.clips) {
                if (clip.type == ClipType::Procedural && clip.procedural.packageId == packageId)
                    fn(clip);
            }
        }
    });
}

} // namespace

// Holds whole documents, which share all that did not change. `apply` belongs to a session that outlives
// its history.
class DocumentEdit : public QUndoCommand
{
public:
    DocumentEdit(std::function<void(const SceneDoc &)> apply, const SceneDoc &before, const SceneDoc &after,
                 const QString &text, int burst)
        : QUndoCommand(text)
        , m_apply(std::move(apply))
        , m_before(before)
        , m_after(after)
        , m_burst(burst)
    {
    }

    void undo() override { m_apply(m_before); }
    void redo() override { m_apply(m_after); }
    int id() const override { return m_burst; }
    bool mergeWith(const QUndoCommand *other) override
    {
        m_after = static_cast<const DocumentEdit *>(other)->m_after;
        setObsolete(m_after == m_before);
        return true;
    }

private:
    std::function<void(const SceneDoc &)> m_apply;
    SceneDoc m_before;
    SceneDoc m_after;
    int m_burst = -1;
};

SceneGraphSession::SceneGraphSession(SceneGraphService *service, AppController *app, const QString &id)
    : m_service(service)
    , m_app(app)
    , m_id(id)
{
    m_history.setUndoLimit(kUndoLimit);
    connect(&m_history, &QUndoStack::indexChanged, this, &SceneGraphSession::historyChanged);
    connect(&m_history, &QUndoStack::undoTextChanged, this, &SceneGraphSession::historyChanged);
    connect(&m_history, &QUndoStack::redoTextChanged, this, &SceneGraphSession::historyChanged);

    m_compileTimer.setSingleShot(true);
    m_compileTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_compileTimer, &QTimer::timeout, this, &SceneGraphSession::compileNow);
    m_writeTimer.setSingleShot(true);
    m_writeTimer.setInterval(kWriteDelayMs);
    connect(&m_writeTimer, &QTimer::timeout, this, [this] {
        // Mid-edit the document is ahead of the script; the result will start the timer again.
        if (!busy())
            write();
    });
    connect(&m_evaluation, &QFutureWatcherBase::finished, this, &SceneGraphSession::finishEvaluation);
    connect(m_app, &AppController::tracksChanged, this, &SceneGraphSession::usesChanged);
}

SceneGraphSession::~SceneGraphSession()
{
    // A stack clears itself on destruction, and says so.
    m_history.disconnect(this);
}

// --- opening ---

QString SceneGraphSession::packageName() const
{
    const QString name = jsonObject(m_shown.manifest).value(QStringLiteral("displayName")).toString();
    return name.isEmpty() ? m_id : name;
}

// The one place that decides it.
bool SceneGraphSession::codeAllowed() const
{
    return !proceduralForId(m_id).codeWithheld;
}

// The files are not the ones the catalog accepted. Has it read them again, so that nothing goes on
// drawing with them and the user is asked.
void SceneGraphSession::withhold()
{
    reloadProceduralCatalog();
    m_app->projectFile()->refreshSceneCode();
    m_app->playback()->refreshFrame();
    emit stateChanged();
}

SceneGraphSession::Files SceneGraphSession::readFiles(const QString &dirPath)
{
    const QDir dir(dirPath);
    Files out;
    const QFileInfo scene(dir.filePath(ProceduralSceneFile::fileName()));
    out.sceneTooLarge = scene.exists() && scene.size() > kMaxSceneBytes;
    if (scene.exists() && !out.sceneTooLarge)
        out.scene = readAll(scene.filePath());
    out.manifest = readAll(dir.filePath(QStringLiteral("procedural.json")));
    out.lua = readAll(dir.filePath(QStringLiteral("main.lua")));
    return out;
}

bool SceneGraphSession::resolvePackage()
{
    const ProceduralPackage package = proceduralForId(m_id);
    if (package.packageDir.isEmpty())
        return false;
    m_dir = QDir::cleanPath(package.packageDir);
    m_scope = ProceduralAuthoringService::isProjectDir(m_dir) ? Scope::Project
              : ProceduralAuthoringService::isUserDir(m_dir) ? Scope::Library
                                                             : Scope::Addon;
    m_assets = {};
    for (const ProceduralAssetFile &file : package.assetFiles) {
        const bool model = file.name.endsWith(QLatin1String(".glb"), Qt::CaseInsensitive);
        (model ? m_assets.models : m_assets.images).append(file.name);
    }
    return true;
}

bool SceneGraphSession::load()
{
    if (!resolvePackage())
        return false;
    m_disk = readFiles(m_dir);
    openDocument();
    return true;
}

void SceneGraphSession::openDocument()
{
    m_compileTimer.stop();
    m_writeTimer.stop();
    m_unwritten = false;
    m_restoring = false;
    m_wantsEvaluation = false;
    m_checking = false;
    m_evaluating = false; // a result under way is for a document that is gone
    m_evaluation.setFuture({});
    m_runErrors.clear();
    m_runWarnings.clear();
    m_scene.reset();
    m_history.clear();
    m_burstKey.clear();
    m_compiled = {};
    m_shownCompiled = {};
    m_shown = {m_disk.lua, m_disk.manifest};
    m_wanted = m_shown;

    m_doc = {};
    if (m_disk.sceneTooLarge) {
        setState(State::Unreadable, tr("The graph of this 3D scene is too large to open"));
    } else if (m_disk.scene.isNull()) {
        setState(State::Script);
    } else if (const ParseResult parsed = parseScene(m_disk.scene); !parsed.ok()) {
        setState(parsed.code == QLatin1String("newer_format") ? State::NewerFormat : State::Unreadable, parsed.message);
    } else {
        m_doc = parsed.doc;
        m_shownGenerator = m_doc.generator;
        if (m_doc.luaSha256 == luaHash(m_disk.lua))
            setState(State::Graph);
        else
            setState(State::ChangedOutside, tr("The script of this 3D scene was changed outside the graph"));
    }

    SceneGraphService::Revision &revision = m_service->m_revisions[m_id];
    if (!revision.scene.isNull() && revision.scene != m_disk.scene)
        ++revision.number;
    revision.scene = m_disk.scene.isNull() ? QByteArray("") : m_disk.scene;

    if (m_state == State::Graph) {
        m_compiled = compile(m_doc, m_assets);
        if (!m_compiled.ok()) {
            m_wanted.reset();
        } else if (luaHash(m_compiled.lua) == luaHash(m_disk.lua)) {
            m_shown.lua = m_compiled.lua; // without a checkout's CRLF
            m_wanted = m_shown;
            m_shownCompiled = m_compiled;
        } else if (m_shownGenerator == kSceneGenerator) {
            // It was saved while it did not run. Say why again; what is shown stays until an edit.
            m_wanted = Content{m_compiled.lua, manifestFor(m_compiled)};
            m_checking = true;
            m_wantsEvaluation = true;
            startEvaluation();
        }
    }
    setSelection({});
    emit documentChanged();
    emit statusChanged();
    emit historyChanged();
    emit usesChanged();
}

void SceneGraphSession::setState(State state, const QString &problem)
{
    m_state = state;
    m_problem = problem;
    emit stateChanged();
}

bool SceneGraphSession::sync()
{
    const QString oldDir = m_dir;
    const AssetNames oldAssets = m_assets;
    if (!resolvePackage())
        return false;
    const Files files = readFiles(m_dir);
    if (files.scene != m_disk.scene || files.sceneTooLarge != m_disk.sceneTooLarge || files.lua != m_disk.lua) {
        m_disk = files;
        openDocument();
        return true;
    }
    m_disk = files;
    const QJsonObject shown = jsonObject(m_shown.manifest);
    const bool upToDate = m_wanted == m_shown;
    m_shown.manifest = withLists(m_disk.manifest, shown.value(QStringLiteral("parameters")),
                                 shown.value(QStringLiteral("texts")));
    if (upToDate)
        m_wanted = m_shown;
    if (m_unwritten && codeAllowed()) {
        // The catalog has read the files, which are behind.
        const ProceduralPackage package =
            ProceduralPackageStore::loadProjectPackage(m_dir, nullptr, {m_shown.manifest, m_shown.lua});
        const auto accepted = filesAccepted(m_dir);
        if (accepted && !*accepted) {
            withhold();
        } else if (accepted && package.valid) {
            replaceProceduralPackage(package);
            m_app->playback()->refreshFrame();
            m_writeTimer.start();
        }
    }
    const bool assetsChanged = m_assets.models != oldAssets.models || m_assets.images != oldAssets.images;
    const bool waited = m_wantsEvaluation && !m_evaluating;
    if (m_state == State::Graph && (assetsChanged || waited || (m_evaluating && oldDir != m_dir)))
        scheduleCompile();
    emit stateChanged();
    emit usesChanged();
    return true;
}

void SceneGraphSession::reload()
{
    if (load())
        showFiles();
}

void SceneGraphSession::showFiles()
{
    if (m_scope != Scope::Project || !codeAllowed())
        return;
    const ProceduralPackage package = ProceduralPackageStore::loadProjectPackage(m_dir);
    const auto accepted = filesAccepted(m_dir);
    if (!accepted)
        return;
    if (!*accepted) {
        withhold();
        return;
    }
    replaceProceduralPackage(package);
    m_app->playback()->refreshFrame();
}

void SceneGraphSession::setClip(const QString &clipId)
{
    if (m_clipId == clipId)
        return;
    m_clipId = clipId;
    emit clipChanged();
}

// --- editing ---

int SceneGraphSession::revision() const
{
    return m_service->revision(m_id);
}

EditContext SceneGraphSession::editContext() const
{
    EditContext context;
    const QHash<QString, ParameterUse> uses = parameterUses();
    for (auto it = uses.cbegin(); it != uses.cend(); ++it)
        context.keyUses.insert(it.key(), it->clips);
    return context;
}

EditResult SceneGraphSession::refuseEdit() const
{
    EditResult out;
    out.doc = m_doc;
    if (m_state == State::Script) {
        out.code = QStringLiteral("script_scene");
        out.message = tr("This 3D scene is a script and has no graph");
    } else if (m_state != State::Graph) {
        out.code = QStringLiteral("changed_outside");
        out.message = m_problem;
    } else if (!codeAllowed()) {
        out.code = QStringLiteral("untrusted_scene_code");
        out.message = withheldMessage();
    }
    return out;
}

Expected<> SceneGraphSession::ensureInProject()
{
    if (m_scope == Scope::Project)
        return {};
    const QString root = activeProceduralRoot();
    if (root.isEmpty())
        return std::unexpected(tr("No project is open to put the 3D scene in"));
    // Reading the catalog again drops what another session shows of its unwritten edits.
    if (SceneGraphSession *open = m_service->session(); open && open != this)
        open->flush();
    const auto copied = ProceduralPackageStore::copyPackage(m_dir, root);
    if (!copied)
        return std::unexpected(copied.error());
    reloadProceduralCatalog();
    m_app->projectFile()->refreshSceneCode();
    if (!resolvePackage() || m_scope != Scope::Project)
        return std::unexpected(tr("The copy of the 3D scene in the project cannot be used"));
    if (readFiles(m_dir) != m_disk) {
        load();
        return std::unexpected(tr("The files of the 3D scene have changed; it was opened again"));
    }
    m_app->projectFile()->markPackagesUnsaved();
    emit stateChanged();
    emit copiedToProject();
    return {};
}

int SceneGraphSession::burstId(const EditOptions &options)
{
    if (options.mergeKey.isEmpty()) {
        m_burstKey.clear();
        return -1;
    }
    const QString key = (options.wholeDrag ? QLatin1Char('d') : QLatin1Char('b')) + options.mergeKey;
    if (key != m_burstKey || (!options.wholeDrag && m_burstClock.elapsed() > kBurstMs))
        ++m_burst;
    m_burstKey = key;
    m_burstClock.restart();
    return m_burst;
}

EditResult SceneGraphSession::apply(const QList<SceneOp> &ops, const EditOptions &options)
{
    if (const EditResult refused = refuseEdit(); !refused.ok())
        return refused;
    EditResult result = applyOps(m_doc, ops, editContext());
    if (!result.ok() || result.doc == m_doc)
        return result;
    if (const auto copied = ensureInProject(); !copied) {
        EditResult failed;
        failed.doc = m_doc;
        failed.code = QStringLiteral("io_error");
        failed.message = copied.error();
        return failed;
    }
    m_history.push(new DocumentEdit([this](const SceneDoc &doc) { setDocument(doc); }, m_doc, result.doc,
                                    options.text.isEmpty() ? tr("Edit scene graph") : options.text, burstId(options)));
    documentEdited();
    return result;
}

// Called by the history, which is half way through its own change then.
void SceneGraphSession::setDocument(const SceneDoc &doc)
{
    m_doc = doc;
    ++m_service->m_revisions[m_id].number;
    m_unwritten = true;
}

void SceneGraphSession::documentEdited()
{
    m_app->projectFile()->markPackagesUnsaved();
    m_writeTimer.start();
    scheduleCompile();
    setSelection(m_selection);
    emit documentChanged();
    emit statusChanged();
}

void SceneGraphSession::undo()
{
    if (!canUndo())
        return;
    m_burstKey.clear();
    m_history.undo();
    documentEdited();
}

void SceneGraphSession::redo()
{
    if (!canRedo())
        return;
    m_burstKey.clear();
    m_history.redo();
    documentEdited();
}

void SceneGraphSession::setSelection(const QStringList &nodes)
{
    QStringList kept;
    for (const QString &id : nodes) {
        if (m_doc.node(id) && !kept.contains(id))
            kept.append(id);
    }
    if (kept == m_selection)
        return;
    m_selection = kept;
    emit selectionChanged();
}

TryResult SceneGraphSession::tryOut(const QList<SceneOp> &ops) const
{
    TryResult out;
    out.edit = refuseEdit();
    if (!out.edit.ok())
        return out;
    out.edit = applyOps(m_doc, ops, editContext());
    if (!out.edit.ok())
        return out;
    const CompileResult compiled = compile(out.edit.doc, m_assets);
    out.errors = compiled.errors;
    out.warnings = compiled.warnings;
    if (!compiled.ok())
        return out;
    const auto outcome = evaluateJob(makeJob({compiled.lua, manifestFor(compiled)}));
    if (outcome->withheld) {
        out.edit.code = QStringLiteral("untrusted_scene_code");
        out.edit.message = withheldMessage();
        return out;
    }
    const Verdict verdict = judge(*outcome, compiled);
    out.errors += verdict.errors;
    out.warnings += verdict.warnings;
    out.scene = outcome->scene;
    out.runs = verdict.runs;
    return out;
}

EditResult SceneGraphSession::setTransform(const QString &nodeId, const TransformEdit &transform,
                                           const EditOptions &options)
{
    if (const EditResult refused = refuseEdit(); !refused.ok())
        return refused;
    EditResult out;
    out.doc = m_doc;
    const SceneNode *node = m_doc.node(nodeId);
    if (!node || node->type != QLatin1String("transform")) {
        out.code = QStringLiteral("not_found");
        out.message = tr("There is no Transform node \"%1\"").arg(nodeId.left(kMaxTextLength));
        return out;
    }

    int trackIndex = -1;
    int clipIndex = -1;
    const Clip *clip = clipOnTimeline(*m_app->project(), m_clipId, &trackIndex, &clipIndex);
    const bool hasClip = clip && clip->type == ClipType::Procedural && clip->procedural.packageId == m_id;

    SceneOp op;
    op.kind = SceneOp::Kind::Set;
    op.node = nodeId;
    QList<std::pair<QString, double>> clipValues;
    const std::pair<QString, std::optional<TransformEdit::Vec3>> given[] = {
        {QStringLiteral("translate"), transform.translate},
        {QStringLiteral("rotate"), transform.rotate},
        {QStringLiteral("scale"), transform.scale},
    };
    for (const auto &[input, value] : given) {
        if (!value)
            continue;
        const bool wired = std::any_of(m_doc.links.cbegin(), m_doc.links.cend(), [&](const SceneLink &link) {
            return link.toNode == nodeId && link.toSocket == input;
        });
        if (wired) {
            out.code = QStringLiteral("type_mismatch");
            out.message = tr("A wire sets this value");
            return out;
        }
        const std::optional<SocketDef> socket = nodeInput(*node, input);
        const QVariantList current = inputValue(*node, *socket).toList();
        QVariantList next;
        for (int i = 0; i < 3; ++i) {
            const QString &part = vectorParts().at(size_t(i));
            const auto exposed = std::find_if(m_doc.exposed.cbegin(), m_doc.exposed.cend(), [&](const ExposedInput &e) {
                return e.node == nodeId && e.input == input && (e.component.isEmpty() || e.component == part);
            });
            const double number = (*value)[size_t(i)];
            if (exposed == m_doc.exposed.cend() || !hasClip) {
                next.append(number);
                continue;
            }
            const QString key = exposed->component.isEmpty() ? parameterKeys(m_doc, *exposed).value(i) : exposed->key;
            clipValues.append({key, number});
            next.append(current.value(i));
        }
        if (next != current)
            op.inputs.insert(input, next);
    }

    if (!op.inputs.isEmpty()) {
        out = apply({op}, options);
        if (!out.ok())
            return out;
    }
    for (const auto &[key, value] : std::as_const(clipValues)) {
        // Each a step of the project's history, unless the caller has a drag session open.
        if (!m_app->setProceduralParam(trackIndex, clipIndex, key, value)) {
            out.code = QStringLiteral("not_found");
            out.message = tr("The clip has no value \"%1\" yet").arg(key);
            return out;
        }
    }
    return out;
}

QHash<QString, ParameterUse> SceneGraphSession::parameterUses() const
{
    QMap<QString, QVariant> defaults;
    for (const EffectParamSpec &spec : proceduralForId(m_id).parameters)
        spec.insertDefault(defaults);
    // "pos.x" is one number of the parameter "pos".
    const auto parameter = [](const QString &key) { return key.section(QLatin1Char('.'), 0, 0); };

    QHash<QString, ParameterUse> uses;
    forEachSceneClip(*m_app->project(), m_id, [&](const Clip &clip) {
        QSet<QString> held;
        QSet<QString> animated;
        for (auto it = clip.procedural.paramKeyframes.cbegin(); it != clip.procedural.paramKeyframes.cend(); ++it) {
            if (!it->keyframes().isEmpty())
                animated.insert(parameter(it.key()));
        }
        for (auto it = clip.procedural.parameters.cbegin(); it != clip.procedural.parameters.cend(); ++it) {
            const auto def = defaults.constFind(it.key());
            if (def == defaults.cend() || *def != it.value())
                held.insert(parameter(it.key()));
        }
        held.unite(animated);
        for (const QString &key : std::as_const(held))
            ++uses[key].clips;
        for (const QString &key : std::as_const(animated))
            ++uses[key].animated;
    });
    return uses;
}

int SceneGraphSession::clipCount() const
{
    return ProceduralAuthoringService::usesInProject(*m_app->project(), m_id);
}

// --- running ---

void SceneGraphSession::scheduleCompile()
{
    if (m_compileTimer.isActive())
        return;
    const qint64 since = m_compileClock.isValid() ? m_compileClock.elapsed() : kCompileIntervalMs;
    m_compileTimer.start(int(std::max<qint64>(0, kCompileIntervalMs - since)));
}

QByteArray SceneGraphSession::manifestFor(const CompileResult &compiled) const
{
    return withLists(m_disk.manifest, compiled.parameters, compiled.texts);
}

void SceneGraphSession::compileNow()
{
    m_compileTimer.stop();
    m_compiled = compile(m_doc, m_assets);
    m_compileClock.restart();
    m_wantsEvaluation = false;
    if (!m_compiled.ok()) {
        m_wanted.reset();
        m_runErrors.clear();
        m_runWarnings.clear();
    } else {
        m_wanted = Content{m_compiled.lua, manifestFor(m_compiled)};
        if (*m_wanted == m_shown) {
            // Node titles and positions, or back to what is shown. The lines still belong to the document.
            m_shownCompiled = m_compiled;
            m_runErrors.clear();
            m_runWarnings.clear();
        } else {
            m_wantsEvaluation = true;
            startEvaluation();
        }
    }
    emit statusChanged();
}

EvaluationJob SceneGraphSession::makeJob(const Content &content) const
{
    const Project &project = *m_app->project();
    EvaluationJob job;
    job.dir = m_dir;
    job.inProject = m_scope == Scope::Project;
    job.overrides = {content.manifest, content.lua};
    job.frameRate = project.fps() > 0 ? project.fps() : 30;
    job.projectSize = QSizeF(project.width(), project.height());
    job.camera = defaultSceneCamera(job.projectSize);
    const Clip *clip = clipOnTimeline(project, m_clipId);
    if (!clip || clip->type != ClipType::Procedural || clip->procedural.packageId != m_id)
        return job;
    // The same as proceduralInputAt() in FrameCompositor.cpp does for the frame at the playhead.
    const TimeUs last = std::max(clip->timelineStart, clip->timelineStart + clip->timelineDuration - 1);
    const TimeUs timelineUs = std::clamp(secondsToUs(m_app->playheadSeconds()), clip->timelineStart, last);
    const ProceduralSource source = clip->procedural.isAnimated()
                                        ? clip->procedural.resolvedAt(timelineUs - clip->timelineStart)
                                        : clip->procedural;
    job.parameters = source.parameters;
    job.seed = source.seed;
    job.sourceTimeUs = clip->timelineToSourceUs(timelineUs);
    if (const Clip *camera = cameraClipAt(project.tracks(), timelineUs))
        job.camera = sceneCameraFromClip(*camera, timelineUs, 1.0, job.projectSize);
    return job;
}

void SceneGraphSession::startEvaluation()
{
    // Without permission it goes on waiting; sync() comes back to it.
    if (m_evaluating || !m_wantsEvaluation || !m_wanted || !codeAllowed())
        return;
    m_wantsEvaluation = false;
    m_evaluating = true;
    m_running = *m_wanted;
    m_runningCompiled = m_compiled;
    m_evaluation.setFuture(QtConcurrent::run(&m_service->m_workers, evaluateJob, makeJob(m_running)));
}

void SceneGraphSession::finishEvaluation()
{
    // settle() may have taken the result before the watcher's signal got here.
    if (!m_evaluating || !m_evaluation.isFinished())
        return;
    const std::shared_ptr<EvaluationOutcome> outcome = m_evaluation.result();
    const Content content = std::exchange(m_running, {});
    const CompileResult compiled = std::exchange(m_runningCompiled, {});
    const bool checking = std::exchange(m_checking, false);
    m_evaluating = false;

    if (outcome->withheld)
        withhold();
    if (outcome->withheld || !codeAllowed()) {
        const bool restoring = std::exchange(m_restoring, false);
        m_wantsEvaluation = !restoring;
        m_checking = checking;
        m_runErrors = {{{}, {}, QStringLiteral("untrusted_scene_code"), withheldMessage()}};
        m_runWarnings.clear();
        emit statusChanged();
        if (restoring)
            emit restoreFinished(false);
        return;
    }

    Verdict verdict = judge(*outcome, compiled);
    const bool current = m_wanted == content && !m_compileTimer.isActive();
    // During a drag an older result still shows, unless what is shown is already the newest.
    if (verdict.runs && !checking && m_wanted != m_shown && !show(content, compiled, *outcome)) {
        verdict.runs = false;
        verdict.errors.append({{}, {}, QStringLiteral("script"), tr("The 3D scene is no longer in the project")});
    }
    if (current) {
        m_runErrors = verdict.errors;
        m_runWarnings = verdict.warnings;
    }

    if (m_restoring) {
        const bool written = verdict.runs && write(true);
        m_restoring = false;
        if (written)
            setState(State::Graph);
        emit statusChanged();
        emit restoreFinished(written);
        return;
    }
    startEvaluation();
    if (!busy() && m_unwritten)
        m_writeTimer.start();
    emit statusChanged();
}

bool SceneGraphSession::show(const Content &content, const CompileResult &compiled, const EvaluationOutcome &outcome)
{
    if (!codeAllowed() || !replaceProceduralPackage(outcome.package))
        return false;
    const bool parameters = json(jsonObject(m_shown.manifest).value(QStringLiteral("parameters"))) != json(compiled.parameters);
    m_shown = content;
    m_shownCompiled = compiled;
    m_shownGenerator = kSceneGenerator;
    m_scene = outcome.scene;
    m_unwritten = true;
    m_app->playback()->refreshFrame();
    if (parameters) {
        QMetaObject::invokeMethod(m_app, "selectedClipDataChanged");
        emit usesChanged();
    }
    emit shown(parameters);
    return true;
}

QList<NodeError> SceneGraphSession::errors() const
{
    return m_compiled.errors + m_runErrors;
}

QList<NodeError> SceneGraphSession::warnings() const
{
    return m_compiled.warnings + m_runWarnings;
}

QList<NodeError> SceneGraphSession::liveErrors() const
{
    ProceduralClipReport report;
    if (m_state != State::Graph || m_clipId.isEmpty()
        || !ProceduralDiagnostics::shared().clip(m_clipId.toStdString(), &report) || report.packageId != m_id.toStdString())
        return {};
    QList<NodeError> out;
    if (!report.error.empty())
        out.append({{}, {}, QStringLiteral("script"), QString::fromStdString(report.error)});
    if (report.scene) {
        for (const std::string &error : report.scene->errors)
            out.append(locateError(m_shownCompiled, QString::fromStdString(error)));
    }
    return out;
}

bool SceneGraphSession::behind() const
{
    return m_state == State::Graph && (m_compileTimer.isActive() || m_wanted != m_shown);
}

bool SceneGraphSession::busy() const
{
    return m_compileTimer.isActive() || m_evaluating;
}

// --- files ---

void SceneGraphSession::settle()
{
    if (m_compileTimer.isActive())
        compileNow();
    while (m_evaluating) {
        m_evaluation.waitForFinished();
        finishEvaluation();
    }
}

bool SceneGraphSession::flush()
{
    settle();
    return write();
}

bool SceneGraphSession::write(bool restore)
{
    m_writeTimer.stop();
    if (!restore && (m_state != State::Graph || !m_unwritten))
        return true;

    const Files now = readFiles(m_dir);
    if (now.scene.isNull() && now.manifest.isNull() && now.lua.isNull()) {
        // A drive that is gone may come back, so the document stays.
        m_app->projectFile()->notify(tr("Couldn’t save the 3D scene: %1 is not there").arg(QDir::toNativeSeparators(m_dir)),
                              QStringLiteral("error"));
        return false;
    }
    if (now.scene != m_disk.scene || now.sceneTooLarge != m_disk.sceneTooLarge || luaHash(now.lua) != luaHash(m_disk.lua)) {
        const bool graphChanged = now.scene != m_disk.scene || now.sceneTooLarge != m_disk.sceneTooLarge;
        m_disk = now;
        if (graphChanged || restore) {
            openDocument();
        } else {
            // The document keeps its last edits, for restoreFromGraph().
            m_shown = {m_disk.lua, m_disk.manifest};
            m_shownCompiled = {};
            m_unwritten = false;
            m_runErrors.clear();
            m_runWarnings.clear();
            setState(State::ChangedOutside, tr("The script of this 3D scene was changed outside the graph"));
            emit statusChanged();
            emit historyChanged();
        }
        showFiles();
        m_app->projectFile()->notify(tr("The files of the 3D scene \"%1\" were changed outside Drift, so the last edits of "
                                 "its graph were not saved").arg(packageName()),
                              QStringLiteral("warning"));
        return false;
    }

    // The shaders and assets, or keys of the manifest that are not the graph's.
    const auto accepted = filesAccepted(m_dir);
    if (!accepted) {
        m_app->projectFile()->notify(tr("Couldn’t save the 3D scene: %1").arg(accepted.error()), QStringLiteral("error"));
        return false;
    }
    if (!*accepted) {
        if (codeAllowed())
            withhold();
        m_app->projectFile()->notify(tr("The last edits of \"%1\" are not saved: files of this 3D scene were changed outside "
                                        "Drift. Choose “Run scene code” to go on").arg(packageName()),
                                     QStringLiteral("warning"));
        return false;
    }

    // Read again, since other keys of the manifest may have been changed by hand and accepted since.
    const QJsonObject shown = jsonObject(m_shown.manifest);
    const QByteArray manifest = withLists(now.manifest, shown.value(QStringLiteral("parameters")),
                                          shown.value(QStringLiteral("texts")));
    SceneDoc doc = m_doc;
    doc.luaSha256 = luaHash(m_shown.lua);
    doc.generator = m_shownGenerator;
    const QByteArray scene = writeScene(doc);
    const bool luaChanged = luaHash(now.lua) != doc.luaSha256;
    const bool manifestChanged = manifest != now.manifest;
    if (restore || luaChanged || manifestChanged || scene != now.scene) {
        const auto written = ProceduralSceneFile::write(m_dir, scene, manifestChanged ? std::optional(manifest) : std::nullopt,
                                                        luaChanged ? std::optional(m_shown.lua) : std::nullopt, restore);
        if (!written) {
            m_app->projectFile()->notify(written.error(), QStringLiteral("error"));
            return false;
        }
    }
    const bool upToDate = m_wanted == m_shown;
    m_disk = {scene, manifest, luaChanged ? m_shown.lua : now.lua};
    m_shown.manifest = manifest;
    if (upToDate)
        m_wanted = m_shown;
    m_service->m_revisions[m_id].scene = scene;
    m_unwritten = false;
    // In case the catalog was read again since the edit was shown, or the manifest had other changes.
    showFiles();
    return true;
}

Expected<> SceneGraphSession::restoreFromGraph()
{
    if (m_state != State::ChangedOutside)
        return std::unexpected(m_problem.isEmpty() ? tr("There is nothing to restore") : m_problem);
    if (m_restoring)
        return {};
    if (!codeAllowed())
        return std::unexpected(withheldMessage());
    if (const auto copied = ensureInProject(); !copied)
        return copied;
    m_runErrors.clear();
    m_runWarnings.clear();
    m_compiled = compile(m_doc, m_assets);
    emit statusChanged();
    if (!m_compiled.ok())
        return std::unexpected(m_compiled.errors.first().message);
    m_wanted = Content{m_compiled.lua, manifestFor(m_compiled)};
    m_restoring = true;
    m_wantsEvaluation = true;
    startEvaluation();
    emit statusChanged();
    return {};
}

Expected<> SceneGraphSession::convertToScript()
{
    if (m_state == State::Script)
        return std::unexpected(tr("This 3D scene is a script already"));
    if (!codeAllowed())
        return std::unexpected(withheldMessage());
    if (!flush())
        return std::unexpected(tr("The last edits of the graph could not be saved"));
    if (const auto copied = ensureInProject(); !copied)
        return copied;
    const auto accepted = filesAccepted(m_dir);
    if (!accepted)
        return std::unexpected(accepted.error());
    if (!*accepted) {
        withhold();
        return std::unexpected(withheldMessage());
    }
    QFile scene(QDir(m_dir).filePath(ProceduralSceneFile::fileName()));
    if (scene.exists() && !scene.remove())
        return std::unexpected(tr("Couldn’t delete %1: %2").arg(QDir::toNativeSeparators(scene.fileName()), scene.errorString()));
    // What was accepted, less the graph.
    ProceduralTrust::trust({ProceduralPackageStore::loadProjectPackage(m_dir, nullptr, {}, /*hashContent=*/true).contentHash});
    m_app->projectFile()->markPackagesUnsaved();
    reload();
    return {};
}

} // namespace drift::scenegraph
