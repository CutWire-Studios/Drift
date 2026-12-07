#pragma once

#include "app/editor/sessions/KeyframeController.h"
#include "app/editor/sessions/KeyframeRows.h"
#include "app/editor/sessions/KeyframeTimeView.h"
#include "app/editor/sessions/KeyframeViews.h"

#include <QAbstractListModel>
#include <QColor>
#include <QPointer>

class KeyframeController;

// The row tree of one Keyframes panel for the selected clip. Rebuilds are diffed against the
// current rows, so a delegate only goes away when its row does. Pointer gestures on the rows are
// KeyframeInteraction's.
class KeyframeRowsModel : public QAbstractListModel
{
    Q_OBJECT

    Q_PROPERTY(QObject *controller READ controller WRITE setController NOTIFY controllerChanged FINAL)
    Q_PROPERTY(KeyframeTimeView *timeView READ timeView WRITE setTimeView NOTIFY timeViewChanged FINAL)
    Q_PROPERTY(int track MEMBER m_track NOTIFY inputsChanged FINAL)
    Q_PROPERTY(int clip MEMBER m_clip NOTIFY inputsChanged FINAL)
    Q_PROPERTY(int revision MEMBER m_revision NOTIFY inputsChanged FINAL)
    Q_PROPERTY(bool sizeLinked MEMBER m_sizeLinked NOTIFY inputsChanged FINAL)
    Q_PROPERTY(bool animatedOnly MEMBER m_animatedOnly NOTIFY inputsChanged FINAL)
    Q_PROPERTY(QString scaleLabel MEMBER m_scaleLabel NOTIFY inputsChanged FINAL)
    Q_PROPERTY(QList<drift::KeyframeCollapse> collapsed READ collapsed NOTIFY inputsChanged FINAL)
    Q_PROPERTY(QList<drift::KeyframeLaneColor> curveColors MEMBER m_curveColors NOTIFY styleChanged FINAL)
    Q_PROPERTY(QList<QColor> curveRamp MEMBER m_curveRamp NOTIFY styleChanged FINAL)
    Q_PROPERTY(QList<drift::KeyframeRow> rows READ rows NOTIFY rowsChanged FINAL)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged FINAL)

public:
    enum Role { RowRole = Qt::UserRole + 1, RowKeyRole };

    explicit KeyframeRowsModel(QObject *parent = nullptr);

    QObject *controller() const;
    void setController(QObject *controller);
    KeyframeTimeView *timeView() const { return m_timeView; }
    void setTimeView(KeyframeTimeView *view);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QList<drift::KeyframeRow> rows() const { return m_rows; }
    int track() const { return m_track; }
    int clip() const { return m_clip; }
    KeyframeController *keyframes() const { return m_controller; }
    // The colour a property's lane and curve are drawn in: its own entry in `curveColors`, else a
    // ramp entry picked by a hash of the id, the same pick Theme.keyframeCurveColor makes.
    Q_INVOKABLE QColor colorFor(const QString &prop) const;
    QList<drift::KeyframeCollapse> collapsed() const { return m_collapsed; }
    // Whether the group's rows are folded in the panel; false for a group with no entry.
    Q_INVOKABLE bool isCollapsed(const QString &group) const;
    // Folds or unfolds a group; the caller rebuilds.
    Q_INVOKABLE void toggleCollapsed(const QString &group);

    const QList<drift::KeyframeRow> &list() const { return m_rows; }
    // Replaces the rows with `next`, inserting and removing only what changed.
    void setRows(const QList<drift::KeyframeRow> &next);

    Q_INVOKABLE void rebuild();
    Q_INVOKABLE void clear();

    Q_INVOKABLE drift::KeyframeRow rowAt(int index) const;
    Q_INVOKABLE QList<drift::KeyframeLaneDot> dots(int index) const;
    Q_INVOKABLE QList<drift::KeyframeRef> refsAt(int index, double seconds, double tolerance) const;
    Q_INVOKABLE QList<drift::KeyframeRef> rowRefs(int index) const;
    Q_INVOKABLE QList<drift::KeyframeRef> allVisibleKeyRefs() const;

    // Row indices are into the flat row list. An empty list means every data row.
    Q_INVOKABLE double prevKeyTime(const QList<int> &indices, double t) const;
    Q_INVOKABLE double nextKeyTime(const QList<int> &indices, double t) const;
    Q_INVOKABLE QList<int> targetIndices(const QStringList &selectedProps, const QString &focusedProp) const;
    Q_INVOKABLE QStringList targetTracks(const QList<int> &indices) const;
    Q_INVOKABLE bool allTargetsKeyed(const QList<int> &indices, double t, double tolerance) const;
    Q_INVOKABLE bool targetsHaveKeys(const QList<int> &indices) const;

signals:
    void controllerChanged();
    void timeViewChanged();
    void inputsChanged();
    void styleChanged();
    void rowsChanged();
    void countChanged();

private:
    QList<int> indicesOrDataRows(const QList<int> &indices) const;
    QList<drift::KeyframeRow> pick(const QList<int> &indices) const;

    QPointer<KeyframeController> m_controller;
    QPointer<KeyframeTimeView> m_timeView;
    int m_track = -1;
    int m_clip = -1;
    int m_revision = 0;
    bool m_sizeLinked = false;
    bool m_animatedOnly = false;
    QString m_scaleLabel;
    QList<drift::KeyframeCollapse> m_collapsed;
    QList<drift::KeyframeLaneColor> m_curveColors;
    QList<QColor> m_curveRamp;

    QList<drift::KeyframePropEntry> m_entries;
    QString m_entriesKey;

    QList<drift::KeyframeRow> m_rows;
};
