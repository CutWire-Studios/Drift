#pragma once

#include "app/editor/sessions/KeyframeViews.h"

#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

// The Keyframes panel's selected keys, addressed by {prop, seconds}. Two refs are the same key
// when they share a property and round to the same microsecond.
class KeyframeSelection : public QObject
{
    Q_OBJECT

    Q_PROPERTY(int count READ count NOTIFY revisionChanged FINAL)
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged FINAL)

public:
    explicit KeyframeSelection(QObject *parent = nullptr);

    int count() const { return m_refs.size(); }
    int revision() const { return m_revision; }

    Q_INVOKABLE static QString keyId(const QString &prop, double seconds);

    Q_INVOKABLE void replace(const QList<drift::KeyframeRef> &refs);
    Q_INVOKABLE void set(const QList<drift::KeyframeRef> &refs) { replace(refs); }
    Q_INVOKABLE void add(const QList<drift::KeyframeRef> &refs);
    Q_INVOKABLE void toggle(const drift::KeyframeRef &ref);
    Q_INVOKABLE void clear();
    Q_INVOKABLE void remove(const QList<drift::KeyframeRef> &refs);
    // True when every ref is selected, and there is at least one.
    Q_INVOKABLE bool hasAll(const QList<drift::KeyframeRef> &refs) const;
    // Applies the selection rules of pressing a key. Returns 0 when the press only deselected
    // (no drag follows), 1 to start a drag, 2 to drag but collapse to the pressed key if no drag
    // happens.
    Q_INVOKABLE int press(int modifiers, const QList<drift::KeyframeRef> &hitRefs);
    Q_INVOKABLE QList<drift::KeyframeRef> refs() const;
    Q_INVOKABLE bool has(const QString &prop, double seconds) const;
    // The earliest and latest selected time; `present` is false when nothing is selected.
    Q_INVOKABLE drift::KeyframeSpan span() const;
    Q_INVOKABLE QStringList props() const;

signals:
    void revisionChanged();

private:
    void assign(const QList<drift::KeyframeRef> &next);

    QList<drift::KeyframeRef> m_refs;
    QHash<QString, int> m_index;
    int m_revision = 0;
};
