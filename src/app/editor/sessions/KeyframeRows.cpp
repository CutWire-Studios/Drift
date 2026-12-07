#include "app/editor/sessions/KeyframeRows.h"

#include <algorithm>
#include <cmath>

namespace KeyframeRows {

namespace {

bool sameKey(const QString &a, double sa, const QString &b, double sb)
{
    return a == b && qRound64(sa * 1e6) == qRound64(sb * 1e6);
}

// A transform lane with one key at the clip's start and nothing animated is just the static value.
QList<drift::KeyframePointView> visibleKeys(bool animated, const QString &group, const QList<drift::KeyframePointView> &keys,
                                     double clipStart)
{
    if (!animated && group == QLatin1String("transform") && keys.size() == 1
        && std::abs(keys.first().seconds - clipStart) < kTimeEps)
        return {};
    return keys;
}

drift::KeyframeRow propRow(const drift::KeyframePropEntry &e)
{
    drift::KeyframeRow r;
    r.type = QStringLiteral("prop");
    r.group = e.group;
    r.label = e.label;
    r.groupLabel = e.groupLabel;
    r.prop = e.prop;
    r.keyProp = e.keyProp;
    r.kind = e.kind;
    r.tracks = e.tracks;
    r.animated = e.animated;
    r.enabled = e.enabled;
    r.min = e.min;
    r.max = e.max;
    r.hasRange = e.hasRange;
    r.decimals = e.decimals;
    r.step = e.step;
    r.base = e.base;
    return r;
}

void fillKeys(drift::KeyframeRow &row, const Options &opts)
{
    QList<QList<drift::KeyframePointView>> lists;
    for (const QString &track : std::as_const(row.tracks)) {
        QList<drift::KeyframePointView> own = visibleKeys(row.animated, row.group,
                                                   opts.keysFor ? opts.keysFor(track) : QList<drift::KeyframePointView>(),
                                                   opts.clipStart);
        lists.append(own);
        row.trackKeys.append(drift::KeyframeTrackKeys{track, own});
    }
    row.keys = unionKeys(lists);
}

const QList<drift::KeyframePointView> *keysOf(const drift::KeyframeRow &row, const QString &track)
{
    for (const drift::KeyframeTrackKeys &tk : row.trackKeys) {
        if (tk.track == track)
            return &tk.keys;
    }
    return nullptr;
}

} // namespace

double secondsOf(const drift::KeyframePointView &key)
{
    return key.seconds;
}

drift::KeyframeRef makeRef(const QString &prop, double seconds)
{
    return drift::KeyframeRef{prop, seconds};
}

QList<drift::KeyframePointView> unionKeys(const QList<QList<drift::KeyframePointView>> &lists)
{
    QList<drift::KeyframePointView> all;
    for (const QList<drift::KeyframePointView> &l : lists)
        all.append(l);
    std::stable_sort(all.begin(), all.end(),
                     [](const drift::KeyframePointView &a, const drift::KeyframePointView &b) { return a.seconds < b.seconds; });
    QList<drift::KeyframePointView> out;
    for (const drift::KeyframePointView &k : std::as_const(all)) {
        if (out.isEmpty() || k.seconds - out.last().seconds > kTimeEps)
            out.append(k);
    }
    return out;
}

QList<drift::KeyframeRow> build(const QList<drift::KeyframePropEntry> &entries, const Options &opts)
{
    struct Group
    {
        QString group;
        QString label;
        QList<drift::KeyframePropEntry> items;
    };
    QList<Group> groups;
    QHash<QString, int> byGroup;
    for (const drift::KeyframePropEntry &e : entries) {
        if (!byGroup.contains(e.group)) {
            byGroup.insert(e.group, groups.size());
            groups.append(Group{e.group, e.groupLabel, {}});
        }
        groups[byGroup.value(e.group)].items.append(e);
    }

    const auto findProp = [](const QList<drift::KeyframePropEntry> &items, const QString &prop) -> const drift::KeyframePropEntry * {
        for (const drift::KeyframePropEntry &i : items) {
            if (i.prop == prop)
                return &i;
        }
        return nullptr;
    };

    QList<drift::KeyframeRow> out;
    for (const Group &grp : std::as_const(groups)) {
        const bool isCollapsed = opts.collapsed.contains(grp.group);
        QList<drift::KeyframeRow> items;
        bool scaleInserted = false;
        const drift::KeyframePropEntry *w = findProp(grp.items, QStringLiteral("scaleX"));
        const drift::KeyframePropEntry *h = findProp(grp.items, QStringLiteral("scaleY"));
        const bool hasSize = opts.sizeLinked && grp.group == QLatin1String("transform") && w && h;
        for (const drift::KeyframePropEntry &e : grp.items) {
            if (hasSize && (e.prop == QLatin1String("scaleX") || e.prop == QLatin1String("scaleY"))) {
                if (scaleInserted)
                    continue;
                scaleInserted = true;
                const bool animated = w->animated || h->animated;
                if (opts.animatedOnly && !animated)
                    continue;
                drift::KeyframeRow r;
                r.type = QStringLiteral("scale");
                r.label = opts.scaleLabel.isEmpty() ? QStringLiteral("Scale") : opts.scaleLabel;
                r.group = grp.group;
                r.groupLabel = grp.label;
                r.kind = QStringLiteral("scalar");
                r.prop = QStringLiteral("scale");
                r.tracks = {QStringLiteral("scaleX"), QStringLiteral("scaleY")};
                r.keyProp = QStringLiteral("scaleX");
                r.animated = animated;
                r.enabled = w->enabled && h->enabled;
                items.append(r);
                continue;
            }
            if (opts.animatedOnly && !e.animated)
                continue;
            items.append(propRow(e));
        }
        if (items.isEmpty())
            continue;

        int count = 0;
        for (drift::KeyframeRow &item : items) {
            fillKeys(item, opts);
            count += item.keys.size();
        }
        drift::KeyframeRow g;
        g.type = QStringLiteral("group");
        g.group = grp.group;
        g.label = grp.label;
        g.count = count;
        g.collapsed = isCollapsed;
        g.children = items;
        out.append(g);
        if (!isCollapsed)
            out.append(items);
    }
    return out;
}

QList<drift::KeyframeRef> refsForRowAt(const drift::KeyframeRow &row, double seconds, double tolerance)
{
    QList<drift::KeyframeRef> refs;
    const QStringList tracks = row.tracks.isEmpty() ? QStringList{row.prop} : row.tracks;
    for (const QString &track : tracks) {
        const QList<drift::KeyframePointView> *keys = keysOf(row, track);
        if (!keys)
            continue;
        int best = -1;
        double bestDist = tolerance;
        for (int j = 0; j < keys->size(); ++j) {
            const double d = std::abs(keys->at(j).seconds - seconds);
            if (d <= bestDist) {
                bestDist = d;
                best = j;
            }
        }
        if (best >= 0)
            refs.append(makeRef(track, keys->at(best).seconds));
    }
    return refs;
}

QList<drift::KeyframeLaneDot> laneDots(const QList<drift::KeyframeRow> &rows, int index)
{
    if (index < 0 || index >= rows.size())
        return {};
    const drift::KeyframeRow &row = rows.at(index);
    QList<drift::KeyframeLaneDot> out;
    const auto dot = [](double seconds, const QList<drift::KeyframeRef> &refs, bool hold) {
        return drift::KeyframeLaneDot{seconds, refs, hold};
    };
    if (!row.isGroup()) {
        for (const drift::KeyframePointView &k : row.keys)
            out.append(dot(k.seconds, refsForRowAt(row, k.seconds), k.hold));
        return out;
    }
    struct Item
    {
        double seconds;
        QList<drift::KeyframeRef> refs;
    };
    QList<Item> all;
    for (const drift::KeyframeRow &child : row.children) {
        for (const drift::KeyframePointView &k : child.keys)
            all.append({k.seconds, refsForRowAt(child, k.seconds)});
    }
    std::stable_sort(all.begin(), all.end(), [](const Item &a, const Item &b) { return a.seconds < b.seconds; });
    double lastSeconds = 0;
    QList<drift::KeyframeRef> lastRefs;
    bool open = false;
    const auto flush = [&]() {
        if (open)
            out.append(dot(lastSeconds, lastRefs, false));
    };
    for (const Item &it : all) {
        if (open && it.seconds - lastSeconds <= kTimeEps) {
            lastRefs.append(it.refs);
        } else {
            flush();
            lastSeconds = it.seconds;
            lastRefs = it.refs;
            open = true;
        }
    }
    flush();
    return out;
}

QList<double> allKeyTimes(const QList<drift::KeyframeRow> &rows)
{
    QList<double> times;
    for (const drift::KeyframeRow &r : rows) {
        if (r.isGroup()) {
            if (!r.collapsed)
                continue;
            for (const drift::KeyframeRow &c : r.children) {
                for (const drift::KeyframePointView &k : c.keys)
                    times.append(k.seconds);
            }
        } else {
            for (const drift::KeyframePointView &k : r.keys)
                times.append(k.seconds);
        }
    }
    return times;
}

double prevKeyTime(const QList<double> &times, double t)
{
    double best = -1;
    for (double s : times) {
        if (s < t - kTimeEps && (best < 0 || s > best))
            best = s;
    }
    return best;
}

double nextKeyTime(const QList<double> &times, double t)
{
    double best = -1;
    for (double s : times) {
        if (s > t + kTimeEps && (best < 0 || s < best))
            best = s;
    }
    return best;
}

Hit hitTest(const QList<drift::KeyframeRow> &rows, const Axis &axis, double x, double y, double contentY,
            double rowHeight, double slop)
{
    const int idx = int(std::floor((y + contentY) / rowHeight));
    if (idx < 0 || idx >= rows.size())
        return {};
    const QList<drift::KeyframeLaneDot> dots = laneDots(rows, idx);
    const drift::KeyframeLaneDot *best = nullptr;
    double bestDist = slop + 0.5;
    for (const drift::KeyframeLaneDot &d : dots) {
        const double dist = std::abs(axis.xFor(d.seconds) - x);
        if (dist < bestDist) {
            bestDist = dist;
            best = &d;
        }
    }
    Hit out;
    out.row = idx;
    if (best) {
        out.hasDot = true;
        out.dot = *best;
        out.refs = best->refs;
        out.seconds = best->seconds;
    } else {
        out.seconds = axis.secondsFor(x);
    }
    return out;
}

QList<drift::KeyframeRef> marqueeRefs(const QList<drift::KeyframeRow> &rows, const Axis &axis, double x0, double x1, double y0,
                               double y1, double contentY, double rowHeight, const QList<drift::KeyframeRef> &base)
{
    const double s0 = axis.secondsFor(x0);
    const double s1 = axis.secondsFor(x1);
    const int first = int(std::floor((y0 + contentY) / rowHeight));
    const int last = int(std::floor((y1 + contentY) / rowHeight));
    QList<drift::KeyframeRef> refs = base;
    for (int r = std::max(0, first); r <= last && r < rows.size(); ++r) {
        for (const drift::KeyframeLaneDot &d : laneDots(rows, r)) {
            if (d.seconds >= s0 && d.seconds <= s1)
                refs.append(d.refs);
        }
    }
    return refs;
}

} // namespace KeyframeRows
