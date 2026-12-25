#pragma once

#include "engine/procedural/ProceduralScene.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace drift {

// What the last evaluation of a clip produced, for the console and MCP results. Written by the
// compositor worker each time a procedural clip is built; read from any thread.
struct ProceduralClipReport
{
    std::string packageId;
    // Script log, errors and stats of the scene last built for the clip; null when the package was
    // missing (see `error`).
    std::shared_ptr<const ProceduralScene> scene;
    // A failure outside the script: "package 'x' is not installed", an invalid package.
    std::string error;
    std::uint64_t serial = 0; // bumps on every update, so a poller can tell a new frame from an old one
};

// How one shader pair of a package compiled on the GL thread.
struct ProceduralShaderStatus
{
    bool ok = false;
    std::string log; // driver output for vertex, fragment and link; empty on a clean build
};

// Process-wide registry of the places errors and logs land. Thread-safe.
class ProceduralDiagnostics
{
public:
    static ProceduralDiagnostics &shared();

    void setClip(const std::string &clipId, ProceduralClipReport report);
    // False when the clip has not been evaluated.
    bool clip(const std::string &clipId, ProceduralClipReport *out) const;
    void clearClip(const std::string &clipId);

    // Keyed by the package's sourceHash and the shader pair's basename, so an edited package starts
    // with a clean log. Reported once a program has been compiled; nothing before the first draw.
    void setShader(const std::string &sourceHash, const std::string &shader, ProceduralShaderStatus status);
    std::map<std::string, ProceduralShaderStatus> shaders(const std::string &sourceHash) const;

    // A clip whose shader has no working variant with scene lights is drawn with its plain one, so the
    // timeline's Light clips do not reach it. Stored beside the shader's own status as an entry
    // "<shader>:sceneLights" that is ok and has a log, renewed by every such draw.
    void setSceneLightsWarning(const std::string &sourceHash, const std::string &shader, const std::string &driverLog);
    // The first such warning of a package, or of the engine's own programs (models, 3D text, splats and the
    // drift.* materials) for kEngineShaders. Empty when scene lights work.
    std::string sceneLightsWarning(const std::string &sourceHash) const;
    static constexpr const char *kEngineShaders = "drift";
    // Whether any package or the engine has such a warning: a cheap test before looking clips up by package.
    bool hasSceneLightsWarning() const;

    // Why the last frame with scene lights is missing shadows they ask for, beyond the limits that
    // activeSceneLights() reports. Empty when it has them all.
    void setSceneShadowsWarning(std::string warning);
    std::string sceneShadowsWarning() const;

    // Both warnings above are set on the render thread while a frame is drawn. A listener is called on
    // that thread, once each time one of them appears, changes or goes, never for a draw that renews the
    // same text, so a listener only has to hand the news over to the thread it belongs to. It must not
    // block or call back into this class. remove returns once no call of it is still running.
    int addSceneWarningsListener(std::function<void()> listener);
    void removeSceneWarningsListener(int id);

private:
    bool storeShaderLocked(const std::string &sourceHash, const std::string &shader, ProceduralShaderStatus status);
    void notifySceneWarningsChanged();

    mutable std::mutex m_mutex;
    std::mutex m_listenerMutex;
    std::map<int, std::function<void()>> m_listeners;
    int m_nextListener = 0;
    std::unordered_map<std::string, ProceduralClipReport> m_clips;
    std::map<std::string, std::map<std::string, ProceduralShaderStatus>> m_shaders;
    std::uint64_t m_serial = 0;
    std::string m_sceneShadowsWarning;
};

} // namespace drift
