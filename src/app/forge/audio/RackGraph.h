#pragma once

#include "app/forge/audio/Rack.h"

namespace drift::forge {

// Where an impulse response lives inside the package: ir/<name>.wav.
QString irPath(const ForgeDoc &doc, const QString &ir);

// Whether `item` is a delay whose low cut, wear, blur or duck (new in Drift 1.1.0) does anything.
// Where it does not, those knobs stay out of the graph, so an older Drift still loads it.
bool usesNewDelayKnobs(const Rack &rack, const RackItem &item);

// The "graph" object of audio-effect.json, as Drift's AudioGraph parser reads it.
QJsonObject rackGraphJson(const ForgeDoc &doc);

}
