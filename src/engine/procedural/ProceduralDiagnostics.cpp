#include "engine/procedural/ProceduralDiagnostics.h"

#include <string_view>

namespace drift {

namespace {
constexpr std::size_t kMaxClips = 256;
constexpr std::size_t kMaxPackages = 64;
constexpr std::string_view kSceneLightsSuffix = ":sceneLights"; // no shader name has a colon
}

ProceduralDiagnostics &ProceduralDiagnostics::shared()
{
    static ProceduralDiagnostics instance;
    return instance;
}

void ProceduralDiagnostics::setClip(const std::string &clipId, ProceduralClipReport report)
{
    std::lock_guard lock(m_mutex);
    if (m_clips.size() >= kMaxClips && !m_clips.count(clipId)) {
        auto oldest = m_clips.begin();
        for (auto it = m_clips.begin(); it != m_clips.end(); ++it) {
            if (it->second.serial < oldest->second.serial)
                oldest = it;
        }
        m_clips.erase(oldest);
    }
    report.serial = ++m_serial;
    m_clips[clipId] = std::move(report);
}

bool ProceduralDiagnostics::clip(const std::string &clipId, ProceduralClipReport *out) const
{
    std::lock_guard lock(m_mutex);
    const auto it = m_clips.find(clipId);
    if (it == m_clips.end())
        return false;
    if (out)
        *out = it->second;
    return true;
}

void ProceduralDiagnostics::clearClip(const std::string &clipId)
{
    std::lock_guard lock(m_mutex);
    m_clips.erase(clipId);
}

void ProceduralDiagnostics::setShader(const std::string &sourceHash, const std::string &shader,
                                      ProceduralShaderStatus status)
{
    std::lock_guard lock(m_mutex);
    storeShaderLocked(sourceHash, shader, std::move(status));
}

bool ProceduralDiagnostics::storeShaderLocked(const std::string &sourceHash, const std::string &shader,
                                              ProceduralShaderStatus status)
{
    if (m_shaders.size() >= kMaxPackages && !m_shaders.count(sourceHash))
        m_shaders.erase(m_shaders.begin());
    auto &stored = m_shaders[sourceHash];
    const auto it = stored.find(shader);
    const bool changed = it == stored.end() || it->second.ok != status.ok || it->second.log != status.log;
    stored[shader] = std::move(status);
    return changed;
}

std::map<std::string, ProceduralShaderStatus> ProceduralDiagnostics::shaders(const std::string &sourceHash) const
{
    std::lock_guard lock(m_mutex);
    const auto it = m_shaders.find(sourceHash);
    return it == m_shaders.end() ? std::map<std::string, ProceduralShaderStatus>{} : it->second;
}

void ProceduralDiagnostics::setSceneLightsWarning(const std::string &sourceHash, const std::string &shader,
                                                  const std::string &driverLog)
{
    std::string log = "scene lights do not reach '" + shader + "': its shader with them does not compile on this GPU";
    if (!driverLog.empty())
        log += ": " + driverLog;
    bool changed = false;
    {
        std::lock_guard lock(m_mutex);
        changed = storeShaderLocked(sourceHash, shader + std::string(kSceneLightsSuffix), {true, std::move(log)});
    }
    if (changed)
        notifySceneWarningsChanged();
}

std::string ProceduralDiagnostics::sceneLightsWarning(const std::string &sourceHash) const
{
    for (const auto &[name, status] : shaders(sourceHash)) {
        if (name.ends_with(kSceneLightsSuffix))
            return status.log;
    }
    return {};
}

bool ProceduralDiagnostics::hasSceneLightsWarning() const
{
    std::lock_guard lock(m_mutex);
    for (const auto &[hash, shaders] : m_shaders) {
        for (const auto &[name, status] : shaders) {
            if (name.ends_with(kSceneLightsSuffix) && !status.log.empty())
                return true;
        }
    }
    return false;
}

void ProceduralDiagnostics::setSceneShadowsWarning(std::string warning)
{
    {
        std::lock_guard lock(m_mutex);
        if (m_sceneShadowsWarning == warning)
            return;
        m_sceneShadowsWarning = std::move(warning);
    }
    notifySceneWarningsChanged();
}

std::string ProceduralDiagnostics::sceneShadowsWarning() const
{
    std::lock_guard lock(m_mutex);
    return m_sceneShadowsWarning;
}

int ProceduralDiagnostics::addSceneWarningsListener(std::function<void()> listener)
{
    std::lock_guard lock(m_listenerMutex);
    m_listeners.emplace(++m_nextListener, std::move(listener));
    return m_nextListener;
}

void ProceduralDiagnostics::removeSceneWarningsListener(int id)
{
    std::lock_guard lock(m_listenerMutex);
    m_listeners.erase(id);
}

void ProceduralDiagnostics::notifySceneWarningsChanged()
{
    std::lock_guard lock(m_listenerMutex);
    for (const auto &[id, listener] : m_listeners)
        listener();
}

} // namespace drift
