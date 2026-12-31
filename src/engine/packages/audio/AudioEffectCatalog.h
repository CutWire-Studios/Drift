#pragma once

#include "core/base/Expected.h"
#include "core/effects/Effect.h"
#include "core/effects/EffectPreset.h"
#include "engine/audio/dsp/AudioEffectRack.h"
#include "engine/audio/dsp/graph/AudioGraph.h"

#include <QList>
#include <QMap>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QVector>

#include <optional>

// File-based audio effect packages: audio-effects/<name>/audio-effect.json.
//
// An audio effect is a chain of JUCE DSP stages applied to a clip's audio in the mixer. Unlike the
// GPU effect catalog there is no built-in baseline — the whole catalog comes from packages, shipped
// as the "audio-effects" addon kind (src/app/online/addons/AddonManager) or found under a local override dir.
//
// The DSP itself is compiled in (src/engine/audio). A manifest either names one of the fixed
// processors ("processor": "echo") or, with "processor": "graph", wires the compiled-in pedals
// into a graph of its own — series chains, parallel or frequency-band splits, modulators and
// impulse responses shipped in the package (see AudioGraph.h). Neither runs package code.

// Presentation hints a manifest may add to a parameter ("advanced", "unit", "scale", "tempoSync").
// A choice parameter needs no extra key: it is the existing "type": "enum" with "options", stored
// as the option's index. None of these reach the DSP.
struct AudioParamMeta
{
    bool advanced = false;  // folded behind "More" in the inspector
    QString unit;           // "ms", "Hz", "dB", "%", ... shown after the value
    bool logScale = false;  // "scale": "log": the slider is logarithmic (needs min > 0)
    bool tempoSync = false; // a millisecond time the inspector offers 1/4, 1/8, ... buttons for
};

// A named set of parameter values from the manifest's "presets". Values are clamped to the
// parameter's range at load; keys the effect does not declare are dropped with a warning.
struct AudioEffectPreset
{
    QString id;
    QString displayName;
    QMap<QString, double> values;
};

// One parsed manifest. `processorId` is "graph" or a legacy processor id; either way `graph` is
// what the rack runs (a legacy processor is a one-pedal graph). `prerollMs` is the lookback a
// correct block needs from an arbitrary timeline position (0 for stateless stages, larger for
// echo tails).
struct AudioEffectEntry
{
    QString id;
    QString displayName;
    QString category; // stable slug: "voice", "transmission", "texture", "space"
    int order = 0;
    QString processorId;
    std::shared_ptr<const drift::audiofx::AudioGraphDesc> graph;
    int prerollMs = 0;
    QList<drift::EffectParamSpec> parameters;
    QMap<QString, AudioParamMeta> paramMeta; // by parameter key; absent means all defaults
    QList<AudioEffectPreset> presets;
    // "editor": a control the inspector shows above the sliders. "equalizer" is the only one; it
    // needs an "eq" pedal and the parameters named after its knobs (kEqBands).
    QString editor;
    QString packageDir; // where it was loaded from; traces the entry back to its addon
    // Lucide file name (no extension) for the Audio FX browser card / inspector chip.
    QString icon;
    // Absolute path to package thumbnail.png (or an explicit "thumbnail" asset), if present.
    QString thumbnailPath;
};

// Parse one package directory without touching the catalog; the error says why it failed.
[[nodiscard]] Expected<AudioEffectEntry> loadAudioEffectPackage(const QString &packageDir);

const QList<AudioEffectEntry> &audioEffectCatalog();
const AudioEffectEntry *audioEffectDefForId(const QString &id);
// The Forge's live-preview slot. Never listed in the catalog or its browsers; lookups by this id
// resolve to the draft. A replaced draft is kept alive for a few more frames because the render
// thread may still hold the pointer handed out for it.
inline constexpr QLatin1String kDraftAudioId{"forge.draft.audio"};
void setDraftAudio(std::optional<AudioEffectEntry> entry);


// Merge each parameter's current instance value (or its default) into a name->value map.
QMap<QString, QVariant> resolvedAudioEffectParameters(const drift::Effect &effect,
                                                      const AudioEffectEntry &def);

// Reduce a clip's effect list to what AudioEffectRack needs. Effects whose catalogId is not in the
// catalog are dropped, which is what makes an uninstalled addon a clean passthrough rather than a
// dropout. `ownerStartUs` is where the clip carrying the effects starts on the timeline: keyframe
// times are relative to it.
QVector<drift::AudioEffectSpec> audioEffectSpecsFor(const QList<drift::Effect> &effects,
                                                    drift::TimeUs ownerStartUs = 0);

QStringList audioEffectPresetIds();

// Milliseconds of `division` of a beat at `bpm`: "1/4" is one beat, "1/8" half, a trailing "d"
// dotted (x1.5) and "t" a triplet (x2/3), so "1/8d" and "1/8t". A result above `maxMs` is halved
// until it fits. 0 for a non-positive bpm or a division it does not know.
[[nodiscard]] double audioTempoSyncMs(double bpm, const QString &division, double maxMs);

// Browser categories in display order (stable id + user-facing label), derived from the catalog.
QList<QPair<QString, QString>> audioEffectCategories();
QString audioEffectCategoryLabel(const QString &categoryId);

// Reload from the given roots, or defaultAudioEffectSearchPaths() when empty.
void reloadAudioEffectCatalog(const QStringList &packageRoots = {});

// Default roots: DRIFT_AUDIO_EFFECTS_DIR, installed "audio-effects" addons, <appDir>/audio-effects
// and <AppDataLocation>/audio-effects — same precedence GPU effects use.
QStringList defaultAudioEffectSearchPaths();
