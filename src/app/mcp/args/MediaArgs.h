#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>
#include <variant>

// Args of the media toolbox's ops, registered in MediaOps.cpp.

namespace drift::mcp {

// A bin asset: its id or name (string), or its bin index (number). resolveAsset reads it.
using MediaAssetRef = std::variant<int, QString>;

inline QJsonValue assetRefJson(const MediaAssetRef &ref)
{
    if (const int *index = std::get_if<int>(&ref))
        return *index;
    return std::get<QString>(ref);
}

// For the ops that take no arguments.
struct MediaNoArgs
{
};

// What the proxy ops' assets / clips / all keys picked.
struct ProxyPick
{
    QStringList ids;
    QJsonArray noMedia;
    bool picked = false;
};

enum class PdfLayout { column, row, grid };

struct ImportMediaArgs
{
    QStringList paths;
    std::optional<QString> folder;
    std::optional<bool> previews;
};

struct ListAssetsArgs
{
    std::optional<bool> usage;
};

struct RemoveUnusedAssetsArgs
{
    std::optional<bool> dry_run;
};

struct RelinkMediaArgs
{
    std::optional<QString> from;
    std::optional<QString> to;
    std::optional<QString> search_dir;
    std::optional<bool> dry_run;
};

struct CreateProxiesArgs
{
    std::optional<QList<MediaAssetRef>> assets;
    std::optional<std::vector<QString>> clips;
    std::optional<bool> all;
    std::optional<bool> all_slow;
};

struct ProxyStatusArgs
{
    std::optional<QList<MediaAssetRef>> assets;
    std::optional<std::vector<QString>> clips;
};

struct RemoveProxiesArgs
{
    std::optional<QList<MediaAssetRef>> assets;
    std::optional<std::vector<QString>> clips;
    std::optional<bool> all;
};

struct RenameAssetArgs
{
    MediaAssetRef asset;
    QString name;
};

struct CreateFolderArgs
{
    QString name;
    std::optional<QString> parent;
};

struct MoveAssetToFolderArgs
{
    MediaAssetRef asset;
    QString folder;
};

struct RenameFolderArgs
{
    QString folder;
    QString name;
};

struct DeleteFolderArgs
{
    QString folder;
    std::optional<bool> recursive;
};

struct RemoveAssetArgs
{
    MediaAssetRef asset;
};

struct SourceLabImportChaptersArgs
{
    std::optional<MediaAssetRef> asset;
};

struct ReplaceAssetArgs
{
    MediaAssetRef asset;
    QString path;
};

struct RefreshAssetArgs
{
    MediaAssetRef asset;
};

struct ExportAssetImageArgs
{
    MediaAssetRef asset;
    QString path;
};

struct ImportMediaBytesArgs
{
    QString data;
    std::optional<QString> name;
    std::optional<QString> path;
};

struct ListFilesArgs
{
    std::optional<QString> dir;
    std::optional<QString> glob;
};

struct ImportUrlArgs
{
    QString url;
    std::optional<QString> name;
    std::optional<bool> import_; // "import" in JSON
};

struct InspectPdfArgs
{
    std::optional<QString> path;
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

struct SetPdfOptionsArgs
{
    std::optional<int> firstPage;
    std::optional<int> lastPage;
    std::optional<PdfLayout> layout;
    std::optional<int> gridColumns;
    std::optional<double> gap;
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

struct RecordScreenArgs
{
    std::optional<QString> audio_input;
    std::optional<bool> system_audio;
    std::optional<int> fps;
};

struct RecordCameraArgs
{
    std::optional<QString> camera;
    std::optional<QString> audio_input;
    std::optional<int> fps;
};

struct SetAssetRotationArgs
{
    MediaAssetRef asset;
    int degrees{};
};

} // namespace drift::mcp
