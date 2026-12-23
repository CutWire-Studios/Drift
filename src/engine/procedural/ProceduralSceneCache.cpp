#include "engine/procedural/ProceduralSceneCache.h"

#include <cstring>
#include <exception>
#include <functional>
#include <unordered_set>
#include <utility>

namespace drift {

namespace {

struct Hasher
{
    std::uint64_t h = 0xcbf29ce484222325ull;

    void word(std::uint64_t w)
    {
        h ^= w;
        h *= 0x100000001b3ull;
        h ^= h >> 29;
    }
    void bytes(const void *data, std::size_t n)
    {
        const auto *p = static_cast<const unsigned char *>(data);
        std::size_t i = 0;
        for (; i + 8 <= n; i += 8) {
            std::uint64_t w;
            std::memcpy(&w, p + i, 8);
            word(w);
        }
        std::uint64_t tail = 0;
        if (i < n)
            std::memcpy(&tail, p + i, n - i);
        word(tail ^ (std::uint64_t(n) << 56));
    }
    template <typename T> void vec(const std::vector<T> &v)
    {
        word(v.size());
        if (!v.empty())
            bytes(v.data(), v.size() * sizeof(T));
    }
};

void appendBits(std::string &out, const void *data, std::size_t n)
{
    out.append(static_cast<const char *>(data), n);
}

template <typename T> void append(std::string &out, const T &value)
{
    appendBits(out, &value, sizeof(T));
}

void appendString(std::string &out, const std::string &s)
{
    append(out, std::uint32_t(s.size()));
    out += s;
}

std::string baseKey(const ProceduralEvalRequest &r)
{
    std::string k;
    appendString(k, r.sourceHash.empty() ? std::to_string(std::hash<std::string>{}(r.source)) : r.sourceHash);
    append(k, r.seed);
    append(k, r.canvas.width);
    append(k, r.canvas.height);
    append(k, r.budgets.maxVertices);
    append(k, r.budgets.maxInstances);
    append(k, r.budgets.luaMemoryBytes);
    append(k, r.budgets.deadlineMs);
    append(k, r.budgets.maxTargets);
    append(k, r.budgets.maxTargetBytes);
    append(k, r.budgets.maxShadowLights);
    for (const auto &[name, p] : r.params) {
        appendString(k, name);
        append(k, int(p.kind));
        append(k, p.number);
        append(k, p.boolean);
        appendString(k, p.string);
        append(k, std::uint32_t(p.vector.size()));
        for (double d : p.vector)
            append(k, d);
    }
    return k;
}

std::string timeKey(const ProceduralEvalRequest &r)
{
    std::string k = "|time";
    append(k, r.time);
    append(k, r.frame);
    return k;
}

std::string cameraKey(const ProceduralCameraInput &c)
{
    std::string k = "|cam";
    appendBits(k, c.eye.data(), sizeof(c.eye));
    appendBits(k, c.right.data(), sizeof(c.right));
    appendBits(k, c.up.data(), sizeof(c.up));
    appendBits(k, c.forward.data(), sizeof(c.forward));
    append(k, c.fov);
    append(k, c.nearPlane);
    append(k, c.farPlane);
    appendBits(k, c.view.data(), sizeof(c.view));
    appendBits(k, c.proj.data(), sizeof(c.proj));
    return k;
}

bool failedOnTime(const ProceduralScene &scene)
{
    for (const std::string &e : scene.errors) {
        if (e.find("time limit") != std::string::npos)
            return true;
    }
    return false;
}

std::uint64_t memoisedHash(const ProceduralMesh &mesh)
{
    std::uint64_t hash = mesh.hashMemo.value.load(std::memory_order_relaxed);
    if (!hash) {
        hash = proceduralMeshHash(mesh);
        mesh.hashMemo.value.store(hash, std::memory_order_relaxed);
    }
    return hash;
}

} // namespace

std::uint64_t proceduralMeshHash(const ProceduralMesh &mesh)
{
    Hasher h;
    h.word(std::uint64_t(mesh.topology));
    h.vec(mesh.position);
    h.vec(mesh.normal);
    h.vec(mesh.uv);
    h.vec(mesh.color);
    h.word(mesh.custom.size());
    for (const ProceduralMesh::Custom &c : mesh.custom) {
        h.bytes(c.name.data(), c.name.size());
        h.word(std::uint64_t(c.components));
        h.vec(c.data);
    }
    h.vec(mesh.indices);
    h.vec(mesh.instances);
    h.vec(mesh.instanceColor);
    return h.h ? h.h : 1; // 0 is reserved for "not hashed"
}

std::size_t proceduralSceneBytes(const ProceduralScene &scene)
{
    std::size_t b = sizeof(ProceduralScene) + scene.lights.size() * sizeof(ProceduralLight)
                    + scene.targets.size() * sizeof(ProceduralTarget) + scene.passes.size() * sizeof(ProceduralPass);
    for (const ProceduralMeshEntry &m : scene.meshes) {
        b += sizeof(ProceduralMeshEntry);
        for (const auto &[name, v] : m.uniforms)
            b += name.size() + v.size() * sizeof(float) + 64;
        for (const auto &[name, ref] : m.textures)
            b += name.size() + ref.size() + 64;
        b += m.trace.capacity() * sizeof(ProceduralTraceStep);
    }
    for (const std::string &line : scene.log)
        b += line.size() + 32;
    for (const std::string &line : scene.errors)
        b += line.size() + 32;
    return b;
}

ProceduralSceneCache::ProceduralSceneCache(std::size_t maxBytes)
    : m_maxBytes(maxBytes)
{
}

ProceduralSceneCache &ProceduralSceneCache::shared()
{
    static ProceduralSceneCache cache;
    return cache;
}

void ProceduralSceneCache::touchLocked(Entry &entry)
{
    m_lru.splice(m_lru.begin(), m_lru, entry.lru);
}

void ProceduralSceneCache::evictLocked()
{
    while (m_bytes > m_maxBytes && !m_lru.empty()) {
        eraseLocked(m_entries.find(m_lru.back()));
    }
}

void ProceduralSceneCache::eraseLocked(std::unordered_map<std::string, Entry>::iterator it)
{
    m_bytes -= it->second.bytes;
    for (const std::uint64_t hash : it->second.meshes) {
        const auto held = m_meshes.find(hash);
        if (--held->second.uses == 0) {
            m_bytes -= held->second.mesh->byteSize();
            m_meshes.erase(held);
        }
    }
    m_lru.erase(it->second.lru);
    m_entries.erase(it);
}

void ProceduralSceneCache::insertLocked(const std::string &key, ScenePtr scene)
{
    if (const auto old = m_entries.find(key); old != m_entries.end())
        eraseLocked(old);
    m_lru.push_front(key);
    Entry entry;
    entry.bytes = proceduralSceneBytes(*scene);
    std::unordered_set<std::uint64_t> seen; // a mesh drawn twice is held once
    for (std::size_t i = 0; i < scene->meshes.size(); ++i) {
        const std::uint64_t hash = scene->meshHashes[i];
        if (!hash || !seen.insert(hash).second)
            continue;
        entry.meshes.push_back(hash);
        HeldMesh &held = m_meshes[hash];
        if (++held.uses == 1) {
            held.mesh = scene->meshes[i].mesh;
            m_bytes += held.mesh->byteSize();
        }
    }
    entry.scene = std::move(scene);
    entry.lru = m_lru.begin();
    m_bytes += entry.bytes;
    m_entries.emplace(key, std::move(entry));
    evictLocked();
}

ProceduralSceneCache::ScenePtr ProceduralSceneCache::evaluate(const ProceduralEvalRequest &request)
{
    const std::string base = baseKey(request);
    const std::string time = timeKey(request);
    const std::string camera = cameraKey(request.camera);
    const std::string timed = base + time;
    const std::string full = timed + camera;
    // A scene is filed under exactly what its script read. A script may read more at one time or from one
    // camera than from another, but one that read only these again finds the same and takes the same way,
    // so whatever is found under any of the four is this request's scene.
    const auto keyFor = [&](bool timeRead, bool cameraRead) {
        return base + (timeRead ? time : std::string()) + (cameraRead ? camera : std::string());
    };

    std::unique_lock lock(m_mutex);
    std::shared_ptr<InFlight> mine;
    for (;;) {
        for (const std::string &key : {base, timed, keyFor(false, true), full}) {
            if (const auto it = m_entries.find(key); it != m_entries.end()) {
                touchLocked(it->second);
                ++m_stats.hits;
                return it->second.scene;
            }
        }
        // By time, though the scene may turn out not to depend on it: other times must not wait for that.
        const auto flying = m_inflight.find(timed);
        if (flying == m_inflight.end()) {
            mine = std::make_shared<InFlight>();
            mine->fullKey = full;
            m_inflight.emplace(timed, mine);
            break;
        }
        // Someone is evaluating this key. If the script ignores the camera its result is ours too;
        // if it reads it, only the same camera shares it, and otherwise we go round again.
        const std::shared_ptr<InFlight> other = flying->second;
        ++m_stats.joined;
        m_done.wait(lock, [&] { return other->done; });
        if (other->result && (!other->result->cameraRead || other->fullKey == full))
            return other->result;
    }
    ++m_stats.evaluations;
    lock.unlock();

    std::shared_ptr<ProceduralScene> scene;
    try {
        scene = std::make_shared<ProceduralScene>(ProceduralEvaluator::evaluate(
            request.source, request.params, request.time, request.camera, request.canvas, request.budgets,
            request.frame, request.seed, request.assets, request.shaders));
    } catch (const std::exception &e) {
        scene = std::make_shared<ProceduralScene>();
        scene->errors.push_back(std::string("evaluation failed: ") + e.what());
    }
    scene->meshHashes.reserve(scene->meshes.size());
    for (const ProceduralMeshEntry &m : scene->meshes)
        scene->meshHashes.push_back(m.mesh ? memoisedHash(*m.mesh) : 0);

    std::vector<std::shared_ptr<const ProceduralMesh>> duplicates; // freed once the lock is gone
    lock.lock();
    // The samples of a motion blur differ in what moves; the rest was only built again.
    for (std::size_t i = 0; i < scene->meshes.size(); ++i) {
        const auto held = m_meshes.find(scene->meshHashes[i]);
        if (held != m_meshes.end() && held->second.mesh != scene->meshes[i].mesh)
            duplicates.push_back(std::exchange(scene->meshes[i].mesh, held->second.mesh));
    }
    ScenePtr result = std::move(scene);
    if (!failedOnTime(*result))
        insertLocked(keyFor(result->timeRead, result->cameraRead), result);
    mine->result = result;
    mine->done = true;
    m_inflight.erase(timed);
    m_done.notify_all();
    return result;
}

void ProceduralSceneCache::setMaxBytes(std::size_t maxBytes)
{
    std::lock_guard lock(m_mutex);
    m_maxBytes = maxBytes;
    evictLocked();
}

void ProceduralSceneCache::clear()
{
    std::lock_guard lock(m_mutex);
    m_entries.clear();
    m_meshes.clear();
    m_lru.clear();
    m_bytes = 0;
}

ProceduralSceneCache::Stats ProceduralSceneCache::stats() const
{
    std::lock_guard lock(m_mutex);
    Stats s = m_stats;
    s.entries = m_entries.size();
    s.bytes = m_bytes;
    return s;
}

} // namespace drift
