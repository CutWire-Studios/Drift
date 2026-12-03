#pragma once

#include "core/base/Expected.h"

#include <QList>
#include <QString>
#include <QStringList>

#include <onnxruntime_cxx_api.h>

#include <functional>

// Loading ONNX Runtime, which Drift does not link.
//
// The runtime is an addon like any other bulky optional thing: the app ships headers only and
// dlopens whichever build the user installed, so the CPU / CUDA / WebGPU decision is theirs and
// costs nobody who does not want it 267 MB. That is only possible because the C++ API is a header
// wrapper over one function table — with ORT_API_MANUAL_INIT defined, `OrtGetApiBase` is the sole
// symbol that has to come from the library, and everything else follows from the table it returns.
//
// The consequence for every caller: nothing in Ort:: may be touched before ensureLoaded() has
// returned true, including construction of an Ort::Env or Ort::MemoryInfo, because until then the
// table pointer is null. That is why env() and cpuMemory() live here instead of being members of
// the four model classes.
namespace drift::ort {

// Addon kinds. "onnxruntime" is a complete runtime distribution and replaces the core;
// "onnxruntime-ep" is a plugin execution provider library that layers onto whatever core is
// loaded (ONNX Runtime >= 1.23), which is how WebGPU reaches AMD and Intel GPUs without a
// second 200 MB core.
inline constexpr char kRuntimeKind[] = "onnxruntime";
inline constexpr char kPluginEpKind[] = "onnxruntime-ep";

struct RuntimeInfo
{
    QString variant; // "cpu", "cuda", "migraphx", "winml", …
    QString version; // ONNX Runtime version, when the directory says
    QString dir;     // root holding lib/
};

struct PluginEp
{
    QString variant; // selection token from the package, e.g. "webgpu"
    QString library; // absolute path
    // Filled in at registration from what the library actually contributed to the env, not from
    // the package — the provider is the authority on what ONNX Runtime will call it.
    QString epName;
    int minApiVersion{};
};

// Idempotent, and cheap after the first call. A failure carries something a user can act
// on; the failure is sticky, so a broken runtime is reported identically to every feature that
// asks rather than retried per model.
[[nodiscard]] Expected<> ensureLoaded();

// Whether a runtime is installed, without loading it. For UI gating — asking this question must
// not have the side effect of pulling 23 MB of library into the process.
bool available();

// Valid only once ensureLoaded() has returned true. The Env is process-wide: ONNX Runtime keeps
// one internally regardless, and plugin EP libraries are registered against it exactly once.
Ort::Env &env();
const Ort::MemoryInfo &cpuMemory();

// What is installed, in search order — the first entry is what ensureLoaded() would pick when no
// variant is preferred.
QList<RuntimeInfo> installedRuntimes();
QList<PluginEp> installedPluginEps();

// The subset of installedPluginEps() the loaded core actually accepted. Empty until env() has
// been constructed.
QList<PluginEp> registeredPluginEps();

// Empty until a runtime is loaded.
QString activeVariant();
QString activeVersion();

// Selection tokens that could work here and now: "cpu", plus "cuda" / "migraphx" when an installed
// core carries the provider, plus one per registered plugin EP. Drives the picker in the Addon Manager.
QStringList selectableVariants();

// The user's choice, from the "ort/variant" setting: "auto" (the default), "cpu", "cuda",
// "migraphx", "webgpu", … DRIFT_ORT_EP overrides it, since it exists to investigate exactly this.
QString preferredVariant();
void setPreferredVariant(const QString &variant);

// True when the choice was made rather than left on "auto". Asking for a provider and quietly
// getting CPU hides exactly what was being investigated, so an explicit choice fails loudly where
// an automatic one falls back.
bool variantExplicit();

// The core a selection token needs loaded. Usually the token itself; on Windows every graphics
// choice other than CUDA ("directml", and whatever the Windows ML catalog contributes, such as
// "migraphx") lives in the "winml" core.
QString coreVariantFor(const QString &variant);

// Why a provider whose libraries live outside the addon cannot work here, in words a user can act
// on, or empty when nothing is known to be wrong. Only "migraphx" has such libraries: the AMD core
// ships without ROCm, which the user installs. Checks files only, so it is safe to ask from the UI.
QString providerSetupProblem(const QString &variant);

// providerSetupProblem(), and then whatever loading the provider's outside libraries ahead of it
// needs, so the provider finds them wherever they were found. Call before appending the provider.
QString prepareProvider(const QString &variant);

// The EP name to hand ONNX Runtime for a plugin-EP variant token, or empty when the variant is
// not a plugin EP registered on this env. Requires the runtime to be loaded.
QString pluginEpNameForVariant(const QString &variant);

// Automatic mode stops trying a provider once it has failed, for the rest of the process. A null
// tag means the provider itself could not be set up (missing CUDA libraries, no device), so every
// model skips it; with a tag only that model does, since one graph lacking a kernel says nothing
// about the others.
void markAutoProviderFailed(const char *tag, const QString &variant);
bool autoProviderFailed(const char *tag, const QString &variant);

// Asks whoever installed a handler (the GUI) which provider to use instead of an explicitly
// chosen one that cannot build a model. Runs on the loading thread and may block until the user
// answers. Returns the variant to retry with, already saved as the preference, or empty to give
// up. Without a handler, or under DRIFT_ORT_EP, it always gives up.
using ProviderFailureHandler =
    std::function<QString(const QString &failedVariant, const QString &error)>;
void setProviderFailureHandler(ProviderFailureHandler handler);
QString askForOtherProvider(const QString &failedVariant, const QString &error);

} // namespace drift::ort
