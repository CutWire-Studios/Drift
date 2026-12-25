#include "app/editor/sessions/KeyframeSelection.h"

#include <QSet>
#include <QtGlobal>

#include <algorithm>
#include <cmath>

KeyframeSelection::KeyframeSelection(QObject *parent) : QObject(parent) {}

QString KeyframeSelection::keyId(const QString &prop, double seconds)
{
    return prop + QLatin1Char('@') + QString::number(qRound64(seconds * 1e6));
}

void KeyframeSelection::assign(const QList<drift::KeyframeRef> &next)
{
    m_refs.clear();
    m_index.clear();
    for (const drift::KeyframeRef &r : next) {
        const QString id = keyId(r.prop, r.seconds);
        if (m_index.contains(id))
            continue;
        m_index.insert(id, m_refs.size());
        m_refs.append(r);
    }
    ++m_revision;
    emit revisionChanged();
}

void KeyframeSelection::replace(const QList<drift::KeyframeRef> &refs)
{
    assign(refs);
}

void KeyframeSelection::add(const QList<drift::KeyframeRef> &refs)
{
    QList<drift::KeyframeRef> next = m_refs;
    next.append(refs);
    assign(next);
}

void KeyframeSelection::toggle(const drift::KeyframeRef &ref)
{
    if (!has(ref.prop, ref.seconds)) {
        add({ref});
        return;
    }
    const QString id = keyId(ref.prop, ref.seconds);
    QList<drift::KeyframeRef> next;
    for (const drift::KeyframeRef &r : std::as_const(m_refs)) {
        if (keyId(r.prop, r.seconds) != id)
            next.append(r);
    }
    assign(next);
}

void KeyframeSelection::clear()
{
    if (m_refs.isEmpty())
        return;
    assign({});
}

void KeyframeSelection::remove(const QList<drift::KeyframeRef> &refs)
{
    QSet<QString> drop;
    for (const drift::KeyframeRef &r : refs)
        drop.insert(keyId(r.prop, r.seconds));
    QList<drift::KeyframeRef> next;
    for (const drift::KeyframeRef &r : std::as_const(m_refs)) {
        if (!drop.contains(keyId(r.prop, r.seconds)))
            next.append(r);
    }
    assign(next);
}

bool KeyframeSelection::hasAll(const QList<drift::KeyframeRef> &refs) const
{
    if (refs.isEmpty())
        return false;
    for (const drift::KeyframeRef &r : refs) {
        if (!has(r.prop, r.seconds))
            return false;
    }
    return true;
}

int KeyframeSelection::press(int modifiers, const QList<drift::KeyframeRef> &hitRefs)
{
    const bool selected = hasAll(hitRefs);
    if (modifiers & (Qt::ControlModifier | Qt::MetaModifier)) {
        if (selected) {
            remove(hitRefs);
            return 0;
        }
        add(hitRefs);
    } else if (modifiers & Qt::ShiftModifier) {
        add(hitRefs);
    } else if (!selected) {
        replace(hitRefs);
    } else {
        return 2;
    }
    return 1;
}

QList<drift::KeyframeRef> KeyframeSelection::refs() const
{
    return m_refs;
}

bool KeyframeSelection::has(const QString &prop, double seconds) const
{
    return m_index.contains(keyId(prop, seconds));
}

drift::KeyframeSpan KeyframeSelection::span() const
{
    if (m_refs.isEmpty())
        return {};
    double start = m_refs.first().seconds;
    double end = start;
    for (const drift::KeyframeRef &r : m_refs) {
        start = std::min(start, r.seconds);
        end = std::max(end, r.seconds);
    }
    return drift::KeyframeSpan{start, end, true};
}

QStringList KeyframeSelection::props() const
{
    QStringList out;
    for (const drift::KeyframeRef &r : m_refs) {
        if (!out.contains(r.prop))
            out.append(r.prop);
    }
    return out;
}

#include "moc_KeyframeSelection.cpp"
