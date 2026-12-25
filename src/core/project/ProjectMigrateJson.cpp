#include "core/project/sources/SourcesJson.h"
#include "core/text/TextJson.h"
#include "core/project/ProjectJson.h"
#include "core/project/ProjectMigrateJson.h"

#include "core/base/Time.h"

namespace drift {
namespace {

using json::Generic;
using Object = Generic::object_t;
using Array = Generic::array_t;

Generic *find(Object &object, std::string_view key)
{
    const auto it = object.find(key);
    return it == object.end() ? nullptr : &it->second;
}

bool has(const Object &object, std::string_view key)
{
    return object.contains(key);
}

QString stringOf(Object &object, std::string_view key)
{
    const Generic *value = find(object, key);
    return value && value->is_string() ? QString::fromStdString(value->get_string()) : QString();
}

double numberOf(Object &object, std::string_view key, double fallback)
{
    const Generic *value = find(object, key);
    return value && value->is_number() ? value->as_number() : fallback;
}

bool boolOf(Object &object, std::string_view key, bool fallback)
{
    const Generic *value = find(object, key);
    return value && value->is_boolean() ? value->get_boolean() : fallback;
}

void put(Generic &doc, std::string_view key, Generic value)
{
    doc[key] = std::move(value);
}

Generic text(std::string value)
{
    Generic out;
    out.data = std::move(value);
    return out;
}

Generic integer(int64_t value)
{
    Generic out;
    out.data = value;
    return out;
}

Generic take(Object &object, std::string_view key)
{
    const auto it = object.find(key);
    if (it == object.end())
        return {};
    Generic value = std::move(it->second);
    object.erase(it);
    return value;
}

void eachObject(Generic *list, const auto &fn)
{
    auto *array = list ? list->get_if<Array>() : nullptr;
    if (!array)
        return;
    for (Generic &item : *array)
        if (item.is_object())
            fn(item);
}

void migrateClipTree(Generic &clip, int version, int canvasW, int canvasH, const QList<QString> &assetOrder,
                     LegacyCarry &carry)
{
    if (version < 2) {
        migrateClipV1Json(clip, assetOrder);
        return;
    }

    QString stabilizePath;
    migrateClipJson(clip, version, canvasW, canvasH, &stabilizePath);
    auto *object = clip.get_if<Object>();
    if (!object)
        return;
    const QString id = stringOf(*object, "id");
    if (!stabilizePath.isEmpty() && !id.isEmpty())
        carry.stabilizePathByClipId.insert(id, stabilizePath);

    if (Generic *style = find(*object, "textStyle"); style && style->is_object())
        migrateTextStyleJson(*style);
    if (Generic *style = find(*object, "shapeStyle"); style && style->is_object())
        migrateShapeStyleJson(*style);
    if (Generic *model = find(*object, "model3d"); model && model->is_object()) {
        const Model3dSource::LegacyPose pose = takeModel3dLegacyPoseJson(*model);
        if (pose.present && !id.isEmpty())
            carry.poseByClipId.insert(id, pose);
        migrateModel3dJson(*model);
    }
    if (Generic *source = find(*object, "vector"); source && source->is_object())
        migrateVectorJson(*source);
    if (Generic *source = find(*object, "pdf"); source && source->is_object())
        migratePdfJson(*source);
    if (Generic *source = find(*object, "procedural"); source && source->is_object())
        migrateProceduralJson(*source);
}

void migrateTrackList(Generic &tracks, int version, int canvasW, int canvasH, const QList<QString> &assetOrder,
                      LegacyCarry &carry)
{
    eachObject(&tracks, [&](Generic &track) {
        migrateTrackJson(track);
        auto *object = track.get_if<Object>();
        if (!object)
            return;
        eachObject(find(*object, "clips"), [&](Generic &clip) {
            migrateClipTree(clip, version, canvasW, canvasH, assetOrder, carry);
        });
        eachObject(find(*object, "transitions"), [](Generic &transition) { migrateTransitionJson(transition); });
    });
}

// One project object (the file's, or one undo state): legacy keys rewritten, version not touched.
void migrateProjectObject(Generic &project, int version, LegacyCarry &carry)
{
    auto *object = project.get_if<Object>();
    if (!object)
        return;

    QList<QString> assetOrder;
    eachObject(find(*object, "assets"), [&](Generic &asset) {
        migrateAssetJson(asset, version);
        if (auto *fields = asset.get_if<Object>())
            assetOrder.append(stringOf(*fields, "id"));
    });
    eachObject(find(*object, "bookmarks"), [&](Generic &bookmark) { migrateBookmarkJson(bookmark, version); });

    const int canvasW = qMax(1, int(numberOf(*object, "width", 1920)));
    const int canvasH = qMax(1, int(numberOf(*object, "height", 1080)));
    if (Generic *tracks = find(*object, "tracks"))
        migrateTrackList(*tracks, version, canvasW, canvasH, assetOrder, carry);
    eachObject(find(*object, "sequences"), [&](Generic &sequence) {
        if (auto *fields = sequence.get_if<Object>()) {
            if (Generic *tracks = find(*fields, "tracks"))
                migrateTrackList(*tracks, version, canvasW, canvasH, assetOrder, carry);
        }
    });
}

// R3 and R4, on the session object the root split lifted out.
void migrateSessionObject(Generic &session)
{
    auto *object = session.get_if<Object>();
    if (!object)
        return;
    if (!has(*object, "playheadUs") && has(*object, "playheadSeconds"))
        put(session, "playheadUs", integer(secondsToUs(numberOf(*object, "playheadSeconds", 0.0))));
    object->erase(std::string_view("playheadSeconds"));

    if (!has(*object, "mediaViewMode") && has(*object, "mediaGridMode"))
        put(session, "mediaViewMode", text(boolOf(*object, "mediaGridMode", true) ? "grid" : "list"));
    object->erase(std::string_view("mediaGridMode"));
}

bool isSplitRoot(const Object &root)
{
    const auto project = root.find(std::string_view("project"));
    return project != root.end() && project->second.is_object() && !has(root, "tracks");
}

} // namespace

void migrateToV49(json::Generic &root, int version, LegacyCarry &carry, QList<MigratedState> &states)
{
    auto *object = root.get_if<Object>();
    if (!object)
        return;

    if (!isSplitRoot(*object)) {
        static constexpr const char *kSessionKeys[] = {
            "playheadUs",     "playheadSeconds", "snapEnabled",         "rippleEnabled", "allowClipOverlap",
            "mediaViewMode",  "mediaGridMode",   "loopWorkArea",        "undoHistorySettings", "guides"};
        Generic session;
        session.data = Object{};
        bool anySession = false;
        for (const char *key : kSessionKeys) {
            if (!has(*object, key))
                continue;
            put(session, key, take(*object, key));
            anySession = true;
        }
        Generic history = take(*object, "undoHistory");
        Generic recovery = take(*object, "__recovery");
        object->erase(std::string_view("version"));

        Generic project = std::move(root);
        root = Generic{};
        root.data = Object{};
        put(root, "version", integer(version));
        put(root, "project", std::move(project));
        if (anySession)
            put(root, "session", std::move(session));
        if (!history.is_null())
            put(root, "undoHistory", std::move(history));
        if (!recovery.is_null())
            put(root, "__recovery", std::move(recovery));
        object = root.get_if<Object>();
    }

    if (Generic *session = find(*object, "session"))
        migrateSessionObject(*session);
    if (Generic *project = find(*object, "project"))
        migrateProjectObject(*project, version, carry);

    Generic *history = find(*object, "undoHistory");
    auto *historyObject = history ? history->get_if<Object>() : nullptr;
    Generic *stateList = historyObject ? find(*historyObject, "states") : nullptr;
    eachObject(stateList, [&](Generic &state) {
        auto *fields = state.get_if<Object>();
        int stateVersion = version;
        if (fields && has(*fields, "version")) {
            stateVersion = qMax(1, int(numberOf(*fields, "version", version)));
            fields->erase(std::string_view("version"));
        }
        MigratedState migrated;
        migrated.version = stateVersion;
        migrateProjectObject(state, stateVersion, migrated.carry);
        states.append(std::move(migrated));
    });
}

} // namespace drift
