#pragma once

#include "app/bin/MediaBinHealth.h"

#include <QAbstractListModel>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

// List model backing RelinkMediaDialog. Holds missing-media rows, scan candidates, and
// user-selected replacement targets in C++ so QML does not maintain JS object arrays.
class RelinkMediaModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countsChanged FINAL)
    Q_PROPERTY(int resolvedCount READ resolvedCount NOTIFY countsChanged FINAL)

public:
    struct Row
    {
        QString asset;
        QString name;
        QString oldPath;
        int clips = 0;
        QString newPath;
        QStringList candidates;
        QString reason;
    };

    enum Role {
        AssetRole = Qt::UserRole + 1,
        NameRole,
        OldPathRole,
        ClipsRole,
        NewPathRole,
        CandidatesRole,
        ReasonRole,
    };
    Q_ENUM(Role)

    explicit RelinkMediaModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return int(m_rows.size()); }
    int resolvedCount() const;

    void setRows(QList<Row> rows);
    void setRowTarget(const QString &oldPath, const QString &newPath);
    void applyReport(const drift::RelinkReport &report);
    void applyMapUpdates(const QVariantMap &map);

    QVariantMap selectedRemap() const;
    Q_INVOKABLE QString defaultOldPrefix() const;

signals:
    void countsChanged();

private:
    QList<Row> m_rows;
};
