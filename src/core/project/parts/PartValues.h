#pragma once

#include "core/base/Expected.h"
#include "core/project/SaveFileJson.h"

#include <QJsonObject>
#include <QString>

// The typed side of the parts: one part's JSON to and from the project structs.
namespace drift::parts {

[[nodiscard]] Expected<Clip> readClipJson(const QJsonObject &clip);
// A track object without its clips.
[[nodiscard]] Expected<Track> readTrackJson(const QJsonObject &track);
[[nodiscard]] Expected<SavedAsset> readAssetJson(const QJsonObject &asset);
[[nodiscard]] Expected<TranscriptPtr> readTranscriptJson(const QJsonObject &transcript);
// Any subset of the project object's keys.
[[nodiscard]] Expected<ProjectDoc> readProjectJson(const QJsonObject &project);
[[nodiscard]] Expected<json::wire::GuidesDoc> readGuidesJson(const QJsonObject &guides);
[[nodiscard]] Expected<json::wire::SessionDoc> readSessionJson(const QJsonObject &session);
[[nodiscard]] Expected<json::wire::RecoveryMeta> readRecoveryJson(const QJsonObject &recovery);

QJsonObject projectDocJson(const ProjectDoc &doc);
QJsonObject sessionJson(const json::wire::SessionDoc &session);
QJsonObject recoveryJson(const json::wire::RecoveryMeta &recovery);
QByteArray trackBytes(const Track &track);
QByteArray projectDocBytes(const ProjectDoc &doc);

// Every feature key of a new clip of this type, including the ones the clip writer leaves out at their
// default. Only clipTypeKeys() may be missing.
QJsonObject defaultClipJson(const QString &type, const QString &adjustmentKind);

bool isKnownClipType(const QString &type);
bool isKnownAdjustmentKind(const QString &kind);

// A part of a newer Drift, without its reserved keys, reduced to what this build knows. Fails when it holds
// something this build cannot represent, such as a new enum value.
[[nodiscard]] Expected<QJsonObject> tolerantPart(const QString &type, const QJsonObject &part);

} // namespace drift::parts
