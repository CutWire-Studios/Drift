#pragma once

#include "core/project/Track.h"
#include "core/project/Transcript.h"

#include <QString>

#include <memory>

drift::Track namedTrack(drift::TrackType type, const QString &id);
std::shared_ptr<drift::Transcript> sampleTranscript();
