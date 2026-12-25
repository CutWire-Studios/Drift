#include "app/forge/audio/Rack.h"

#include "app/forge/doc/WireJson.h"

#include <variant>

namespace drift::forge::wire::rack {

struct KnobRef
{
    QString param;
};

// A number, a switch or {"param": name}; a number first so a missing value reads as 0.
using Knob = std::variant<double, bool, KnobRef>;

struct Lane;

struct Item
{
    QString id;
    QString type;
    std::optional<std::map<std::string, Knob>> knobs;
    std::optional<Knob> bypass;
    std::optional<QString> ir;
    std::optional<QString> mode;
    std::optional<bool> crossfade;
    std::optional<Knob> blend;
    std::optional<std::vector<Knob>> crossovers;
    std::optional<std::vector<Lane>> lanes;
    Map extra;
};

struct Lane
{
    QString id;
    double gain = 1;
    std::vector<Item> chain;
    Map extra;
};

struct Modulator
{
    QString id;
    QString type;
    std::map<std::string, Knob> knobs;
    std::optional<std::vector<double>> steps;
    std::optional<QString> source;
    Map extra;
};

struct Route
{
    QString id;
    QString from;
    QString to;
    QString knob;
    Knob depth;
    Map extra;
};

struct Rack
{
    std::vector<Item> chain;
    std::vector<Modulator> modulators;
    std::vector<Route> routes;
    Map extra;
};

}

template <>
struct glz::meta<drift::forge::wire::rack::KnobRef>
{
    using T = drift::forge::wire::rack::KnobRef;
    static constexpr auto value = glz::object("param", &T::param);
};

template <>
struct glz::meta<drift::forge::wire::rack::Item>
{
    using T = drift::forge::wire::rack::Item;
    static constexpr auto value = glz::object("id", &T::id, "type", &T::type, "knobs", &T::knobs, "bypass", &T::bypass,
                                              "ir", &T::ir, "mode", &T::mode, "crossfade", &T::crossfade, "blend",
                                              &T::blend, "crossovers", &T::crossovers, "lanes", &T::lanes);
    static constexpr auto unknown_read = &T::extra;
    static constexpr auto unknown_write = &T::extra;
};

template <>
struct glz::meta<drift::forge::wire::rack::Lane>
{
    using T = drift::forge::wire::rack::Lane;
    static constexpr auto value = glz::object("id", &T::id, "gain", &T::gain, "chain", &T::chain);
    static constexpr auto unknown_read = &T::extra;
    static constexpr auto unknown_write = &T::extra;
};

template <>
struct glz::meta<drift::forge::wire::rack::Modulator>
{
    using T = drift::forge::wire::rack::Modulator;
    static constexpr auto value = glz::object("id", &T::id, "type", &T::type, "knobs", &T::knobs, "steps", &T::steps,
                                              "source", &T::source);
    static constexpr auto unknown_read = &T::extra;
    static constexpr auto unknown_write = &T::extra;
};

template <>
struct glz::meta<drift::forge::wire::rack::Route>
{
    using T = drift::forge::wire::rack::Route;
    static constexpr auto value = glz::object("id", &T::id, "from", &T::from, "to", &T::to, "knob", &T::knob, "depth",
                                              &T::depth);
    static constexpr auto unknown_read = &T::extra;
    static constexpr auto unknown_write = &T::extra;
};

template <>
struct glz::meta<drift::forge::wire::rack::Rack>
{
    using T = drift::forge::wire::rack::Rack;
    static constexpr auto value = glz::object("chain", &T::chain, "modulators", &T::modulators, "routes", &T::routes);
    static constexpr auto unknown_read = &T::extra;
    static constexpr auto unknown_write = &T::extra;
};

namespace drift::forge {

namespace {

namespace rw = wire::rack;

KnobValue knobOf(const rw::Knob &k)
{
    if (const auto *n = std::get_if<double>(&k))
        return KnobValue::num(*n);
    if (const auto *b = std::get_if<bool>(&k))
        return KnobValue::flag(*b);
    return KnobValue::ref(std::get<rw::KnobRef>(k).param);
}

rw::Knob wireOf(const KnobValue &k)
{
    if (k.bound())
        return rw::KnobRef{k.param};
    if (k.isBool)
        return k.number != 0;
    return k.number;
}

QMap<QString, KnobValue> knobsOf(const std::map<std::string, rw::Knob> &in)
{
    QMap<QString, KnobValue> out;
    for (const auto &[key, v] : in)
        out.insert(QString::fromStdString(key), knobOf(v));
    return out;
}

std::map<std::string, rw::Knob> wireOf(const QMap<QString, KnobValue> &knobs)
{
    std::map<std::string, rw::Knob> out;
    for (auto it = knobs.begin(); it != knobs.end(); ++it)
        out.emplace(it.key().toStdString(), wireOf(it.value()));
    return out;
}

std::vector<RackItem> chainOf(const std::vector<rw::Item> &in)
{
    std::vector<RackItem> out;
    for (const rw::Item &w : in) {
        RackItem item;
        item.id = w.id;
        item.type = w.type;
        item.extra = wire::toObject(w.extra);
        if (item.isSplit()) {
            item.mode = w.mode.value_or(QString());
            item.crossfade = w.crossfade.value_or(false);
            if (w.blend)
                item.blend = knobOf(*w.blend);
            if (w.crossovers) {
                QList<KnobValue> c;
                for (const rw::Knob &k : *w.crossovers)
                    c.append(knobOf(k));
                item.crossovers = c;
            }
            for (const rw::Lane &l : w.lanes.value_or(std::vector<rw::Lane>()))
                item.lanes.push_back({l.id, l.gain, chainOf(l.chain), wire::toObject(l.extra)});
        } else {
            if (w.knobs)
                item.knobs = knobsOf(*w.knobs);
            if (w.bypass)
                item.bypass = knobOf(*w.bypass);
            item.ir = w.ir.value_or(QString());
        }
        out.push_back(std::move(item));
    }
    return out;
}

std::vector<rw::Item> wireOf(const std::vector<RackItem> &chain)
{
    std::vector<rw::Item> out;
    for (const RackItem &item : chain) {
        rw::Item w;
        w.id = item.id;
        w.type = item.type;
        w.extra = wire::fromObject(item.extra);
        if (item.isSplit()) {
            w.mode = item.mode;
            if (item.crossfade)
                w.crossfade = true;
            if (item.blend)
                w.blend = wireOf(*item.blend);
            if (item.crossovers) {
                std::vector<rw::Knob> c;
                for (const KnobValue &v : *item.crossovers)
                    c.push_back(wireOf(v));
                w.crossovers = std::move(c);
            }
            std::vector<rw::Lane> lanes;
            for (const SplitLane &lane : item.lanes)
                lanes.push_back({lane.id, lane.gain, wireOf(lane.chain), wire::fromObject(lane.extra)});
            w.lanes = std::move(lanes);
        } else {
            w.knobs = wireOf(item.knobs);
            if (item.bypass)
                w.bypass = wireOf(*item.bypass);
            if (!item.ir.isEmpty())
                w.ir = item.ir;
        }
        out.push_back(std::move(w));
    }
    return out;
}

}

Expected<Rack> Rack::fromJson(const QJsonObject &o)
{
    const auto read = json::readTolerant<rw::Rack>(wire::compactBytes(o));
    if (!read)
        return std::unexpected(read.error());
    Rack r;
    r.chain = chainOf(read->chain);
    for (const rw::Modulator &m : read->modulators) {
        Modulator mod;
        mod.id = m.id;
        mod.type = m.type;
        mod.knobs = knobsOf(m.knobs);
        if (m.steps)
            mod.steps = QList<double>(m.steps->begin(), m.steps->end());
        mod.source = m.source.value_or(QString());
        mod.extra = wire::toObject(m.extra);
        r.modulators.append(mod);
    }
    for (const rw::Route &q : read->routes)
        r.routes.append({q.id, q.from, q.to, q.knob, knobOf(q.depth), wire::toObject(q.extra)});
    r.extra = wire::toObject(read->extra);
    return r;
}

QJsonObject Rack::toJson() const
{
    rw::Rack w;
    w.chain = wireOf(chain);
    for (const Modulator &m : modulators) {
        rw::Modulator j;
        j.id = m.id;
        j.type = m.type;
        j.knobs = wireOf(m.knobs);
        if (m.steps)
            j.steps = std::vector<double>(m.steps->begin(), m.steps->end());
        if (!m.source.isEmpty())
            j.source = m.source;
        j.extra = wire::fromObject(m.extra);
        w.modulators.push_back(std::move(j));
    }
    for (const ModRoute &r : routes)
        w.routes.push_back({r.id, r.from, r.to, r.knob, wireOf(r.depth), wire::fromObject(r.extra)});
    w.extra = wire::fromObject(extra);
    return wire::parseObject(json::write(w));
}

Rack rackOf(const ForgeDoc &doc)
{
    return doc.audio ? Rack::fromJson(doc.audio->value("rack").toObject()).value_or(Rack{}) : Rack{};
}

ForgeDoc withRack(const ForgeDoc &doc, const Rack &rack)
{
    ForgeDoc d = doc;
    QJsonObject audio = d.audio.value_or(QJsonObject());
    audio["rack"] = rack.toJson();
    d.audio = audio;
    return d;
}

QString builtinIr(const QString &ir)
{
    static const QString prefix = QStringLiteral("builtin:");
    return ir.startsWith(prefix) ? ir.mid(prefix.size()) : QString();
}

void walkRack(std::vector<RackItem> &chain, const std::function<void(const Located &)> &fn, int depth, SplitLane *lane)
{
    for (size_t i = 0; i < chain.size(); ++i) {
        fn({&chain[i], &chain, int(i), depth, lane});
        if (chain[i].isSplit())
            for (SplitLane &l : chain[i].lanes)
                walkRack(l.chain, fn, depth + 1, &l);
    }
}

void walkRack(const std::vector<RackItem> &chain, const std::function<void(const RackItem &, int)> &fn, int depth)
{
    for (const RackItem &item : chain) {
        fn(item, depth);
        for (const SplitLane &l : item.lanes)
            walkRack(l.chain, fn, depth + 1);
    }
}

Located findItem(Rack &rack, const QString &id)
{
    Located found;
    walkRack(rack.chain, [&](const Located &at) {
        if (!found.item && at.item->id == id)
            found = at;
    });
    return found;
}

RackItem *pedalAt(Rack &rack, const QString &id)
{
    RackItem *item = findItem(rack, id).item;
    return item && !item->isSplit() ? item : nullptr;
}

RackItem *splitAt(Rack &rack, const QString &id)
{
    RackItem *item = findItem(rack, id).item;
    return item && item->isSplit() ? item : nullptr;
}

int itemCount(const Rack &rack)
{
    int n = 0;
    walkRack(rack.chain, [&](const RackItem &, int) { ++n; });
    return n;
}

SlotList slotList(Rack &rack, const Slot &slot)
{
    if (slot.lane.isEmpty())
        return {&rack.chain, 0};
    SlotList found;
    walkRack(rack.chain, [&](const Located &at) {
        if (found.list || !at.item->isSplit())
            return;
        for (SplitLane &l : at.item->lanes)
            if (l.id == slot.lane)
                found = {&l.chain, at.depth + 1};
    });
    return found;
}

}
