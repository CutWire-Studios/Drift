#pragma once

#include <QByteArrayView>
#include <QJsonObject>
#include <QList>
#include <QString>

#include <string_view>

namespace drift::mcp {

class McpDispatcher;

// What the catalog lists for an op, besides its inputSchema.
struct OpSpec
{
    const char *name = nullptr;
    const char *toolbox = nullptr;
    const char *when = nullptr;
    const char *description = nullptr;
    bool readOnly = false;
    bool destructive = false;
    bool idempotent = false;
};

// Where and why a strict parse of an op's args failed. code is the Glaze error name and custom
// its extra text (the missing key for missing_key); both point at static storage.
struct ArgsParseError
{
    std::string_view code;
    std::string_view custom;
    qsizetype at = 0;
};

// One op with typed args. Built by makeOp (McpOpThunk.h) in the args/*Ops.cpp files.
struct RegisteredOp
{
    OpSpec spec;
    // glz::write_json_schema of the op's Args, converted once when the registry is built.
    QJsonObject schema;
    // Parses json into the op's Args. On failure fills *error and returns {}; otherwise runs the
    // handler on *dispatcher, or with a null dispatcher (a dry run) returns ok().
    QJsonObject (*run)(McpDispatcher *dispatcher, QByteArrayView json, ArgsParseError *error) = nullptr;
};

// Every registered op, in registration order. Ops not yet migrated live in McpCatalog's legacy
// list instead; the catalog lists both.
const QList<RegisteredOp> &registeredOps();
const RegisteredOp *registeredOp(const QString &name);

// Parses args strictly and runs the op (dispatcher null: parse only). A parse failure is
// {ok:false, error:"bad_args", detail} naming the key and what it expected.
QJsonObject runRegisteredOp(const RegisteredOp &op, McpDispatcher *dispatcher, const QJsonObject &args);

// One per toolbox, in args/<Toolbox>Ops.cpp, called in toolbox order by registeredOps().
void addMediaOps(QList<RegisteredOp> &ops);
void addTimelineOps(QList<RegisteredOp> &ops);
void addCanvasOps(QList<RegisteredOp> &ops);
void addPlaybackOps(QList<RegisteredOp> &ops);
void addTextOps(QList<RegisteredOp> &ops);
void addEffectsOps(QList<RegisteredOp> &ops);
void addProjectOps(QList<RegisteredOp> &ops);
void addKeyframesOps(QList<RegisteredOp> &ops);
void addSpeedOps(QList<RegisteredOp> &ops);
void addUiOps(QList<RegisteredOp> &ops);
void addShapesOps(QList<RegisteredOp> &ops);
void addMotionOps(QList<RegisteredOp> &ops);
void addModel3dOps(QList<RegisteredOp> &ops);
void addSubtitlesOps(QList<RegisteredOp> &ops);
void addSegmentationOps(QList<RegisteredOp> &ops);
void addAiOps(QList<RegisteredOp> &ops);
void addAudioOps(QList<RegisteredOp> &ops);
void addSceneOps(QList<RegisteredOp> &ops);
void addMulticamOps(QList<RegisteredOp> &ops);
void addMarketOps(QList<RegisteredOp> &ops);
void addTranscriptOps(QList<RegisteredOp> &ops);
void addVoiceOps(QList<RegisteredOp> &ops);
void addProceduralOps(QList<RegisteredOp> &ops);
void addGeneratorsOps(QList<RegisteredOp> &ops);

} // namespace drift::mcp
