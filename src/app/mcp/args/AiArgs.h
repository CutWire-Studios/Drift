#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <optional>

// Args of the ai toolbox's ops, registered in AiOps.cpp.

namespace drift::mcp {

enum class DepthQuality { draft, high };
enum class VoiceStem { vocals, accompaniment };

struct DenoiseStatusArgs {};

struct CancelDenoiseArgs {};

struct VoiceIsolationStatusArgs {};

struct CancelVoiceIsolationArgs {};

struct IsolateVoiceArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    VoiceStem stem{};
};

struct AiCapabilitiesArgs {};

struct FaceDetectionStatusArgs {};

struct CancelFaceDetectionArgs {};

struct ListAddonsArgs {};

struct ApplyDenoiseArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

struct DetectFacesArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

struct ClearFaceTrackArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

struct ClearDepthArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

struct ListFaceTrackArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

struct MaskFacesArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<double> padding;
};

struct EstimateDepthArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<DepthQuality> quality;
};

struct SampleDepthArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    double x{};
    double y{};
    std::optional<double> time;
};

struct InstallAddonArgs
{
    QString id;
};

struct AddonDetailsArgs
{
    QString id;
};

struct CancelAddonInstallArgs
{
    QString id;
};

struct GetJobArgs
{
    QString id;
};

struct CancelJobArgs
{
    QString id;
};

struct InstallAddonsArgs
{
    QStringList ids;
};

struct SetAccelerationArgs
{
    QString variant;
};

} // namespace drift::mcp
