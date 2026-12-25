#pragma once

#include "engine/repair/QuickHealth.h"
#include "engine/repair/RepairExport.h"
#include "engine/repair/RepairTypes.h"

#include <QAbstractListModel>
#include <QString>

#include <atomic>
#include <memory>

// The Media Repair workspace's file list (EditorState.mediaRepair.files). Rows are owned and
// changed by MediaRepairController; QML only reads them.
class MediaRepairFileModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)

public:
    enum Role {
        FileIdRole = Qt::UserRole + 1,
        NameRole,
        PathRole,
        AssetIdRole,
        // "ok", "damaged" or "" (unknown / still checking).
        HealthRole,
        HealthReasonRole,
        // "idle", "scanning", "done", "failed" or "cancelled".
        StateRole,
        ProgressRole,
        PhaseRole,
        ErrorRole,
        // "pending" until a scan reports, then "healthy", "damaged" or "unrecoverable".
        VerdictRole,
        FrameCountRole,
        DecodedFramesRole,
        BadFramesRole,
        RecoveredFramesRole,
        FileSizeRole,
        ReferencePathRole,
        NeedsReferenceRole,
        CurrentRole,
    };
    Q_ENUM(Role)

    struct Entry
    {
        QString id;
        QString path;
        QString name;
        QString assetId;
        drift::repair::QuickHealth health;
        bool healthKnown = false;
        QString state = QStringLiteral("idle");
        double progress = 0.0;
        QString phase;
        QString error;
        QString referencePath;
        std::shared_ptr<const drift::repair::FileReport> report;
        // longestCleanRange(*report), worked out once when the report lands.
        drift::repair::CleanRange clean;
        QString scanJobId;
        std::shared_ptr<std::atomic<bool>> cancel;
    };

    explicit MediaRepairFileModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return int(m_entries.size()); }

    int indexOf(const QString &fileId) const;
    int indexOfPath(const QString &path) const;
    const Entry *entry(const QString &fileId) const;
    Entry *entry(const QString &fileId);
    const QList<Entry> &entries() const { return m_entries; }

    void append(const Entry &entry);
    void remove(const QString &fileId);
    // Call after changing an entry in place.
    void touch(const QString &fileId, const QList<int> &roles = {});
    void setCurrent(const QString &fileId);

    // Frames requestFrame and exports address: recovered units when carved, else indexed samples.
    static int frameCount(const drift::repair::FileReport &report);

signals:
    void countChanged();

private:
    QList<Entry> m_entries;
    QString m_current;
};
