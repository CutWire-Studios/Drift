#pragma once

#include "app/farm/RenderTask.h"

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <optional>

// The bodies the farm coordinator and its workers exchange over HTTP, and the JSON lines the editor
// and a `--worker` child exchange over stdio. Member names are the JSON keys.
namespace drift::farm::wire {

struct MediaOffer
{
    QString path;
    QString hash;
    double size = 0;
    QString name;
};

struct AddonOffer
{
    QString id;
    QString version;
    QString name;
};

struct TaskOffer
{
    QString id;
    QVariantMap settings;
    QString ext;
    QList<MediaOffer> media;
    QList<AddonOffer> addons;
    bool muteAudio = false;
    double expectedFrames = 0;
};

struct RegisterRequest
{
    QString name;
    QString gpu;
    QStringList encoders;
};

struct RegisterReply
{
    QString workerId;
};

struct PollReply
{
    std::optional<TaskOffer> task;
};

struct BeatRequest
{
    QString task;
    double fraction = 0;
};

struct BeatReply
{
    bool cancel = false;
};

struct DoneRequest
{
    QString worker;
    bool ok = false;
    QString error;
    double frames = 0;
};

struct ErrorReply
{
    QString error;
};

struct WorkerCommand
{
    QString cmd;
    std::optional<RenderTask> task;
};

struct WorkerEvent
{
    QString event;
    std::optional<double> fraction;
    std::optional<bool> ok;
    std::optional<QString> error;
    std::optional<double> frames;
    std::optional<QString> outputPath;
};

} // namespace drift::farm::wire
