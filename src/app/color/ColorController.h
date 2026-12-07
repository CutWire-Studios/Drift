#pragma once

#include "core/base/Expected.h"
#include "app/color/ScopesController.h"
#include "app/qmldata/KeyValueEntry.h"

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

class AppController;
class LookThumbnailService;

struct ColorFinishingEntry
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
public:
    QString id;
    QString label;
    bool operator==(const ColorFinishingEntry &) const = default;
};

struct ColorFinishingParam
{
    Q_GADGET
    Q_PROPERTY(QString key MEMBER key FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString type MEMBER type FINAL)
    Q_PROPERTY(double min MEMBER min FINAL)
    Q_PROPERTY(double max MEMBER max FINAL)
    Q_PROPERTY(QVariant defaultValue MEMBER defaultValue FINAL)
    Q_PROPERTY(double step MEMBER step FINAL)
    Q_PROPERTY(QString group MEMBER group FINAL)
public:
    QString key;
    QString label;
    QString type;
    double min = 0.0;
    double max = 0.0;
    QVariant defaultValue;
    double step = 0.0;
    QString group;
    bool operator==(const ColorFinishingParam &) const = default;
};

struct ColorLookEntry
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString category MEMBER category FINAL)
    Q_PROPERTY(bool userInstalled MEMBER userInstalled FINAL)
public:
    QString id;
    QString label;
    QString category;
    bool userInstalled = false;
    bool operator==(const ColorLookEntry &) const = default;
};

// A finishing effect on the selected clip: `present` is false when the host has no such effect,
// and then `params` is empty.
struct ColorTargetFinishing
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(bool present MEMBER present FINAL)
    Q_PROPERTY(int index MEMBER index FINAL)
    Q_PROPERTY(bool enabled MEMBER enabled FINAL)
    Q_PROPERTY(QList<drift::KeyValueEntry> params MEMBER params FINAL)
    Q_PROPERTY(QStringList animatedKeys MEMBER animatedKeys FINAL)
public:
    QString id;
    QString label;
    bool present = false;
    int index = -1;
    bool enabled = false;
    QList<drift::KeyValueEntry> params;
    QStringList animatedKeys;
    // Keyed lookup of a param value; invalid (undefined in QML) when the key is absent.
    Q_INVOKABLE QVariant param(const QString &key) const
    {
        for (const drift::KeyValueEntry &entry : params) {
            if (entry.key == key)
                return entry.value;
        }
        return {};
    }
    bool operator==(const ColorTargetFinishing &) const = default;
};

// The grade on the selected clip, as the colour panel shows it. Every field is valid when
// `hasTarget` is false too (empty strings, zeros, no params), so QML reads it without guards.
struct ColorTarget
{
    Q_GADGET
    Q_PROPERTY(bool hasTarget MEMBER hasTarget FINAL)
    Q_PROPERTY(int selectionCount MEMBER selectionCount FINAL)
    Q_PROPERTY(bool canApplyToAll MEMBER canApplyToAll FINAL)
    Q_PROPERTY(QString timelineGradeId MEMBER timelineGradeId FINAL)
    Q_PROPERTY(QString timelineGradeName MEMBER timelineGradeName FINAL)
    Q_PROPERTY(bool gradeEnabled MEMBER gradeEnabled FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString sourceClipId MEMBER sourceClipId FINAL)
    Q_PROPERTY(bool hasGrade MEMBER hasGrade FINAL)
    Q_PROPERTY(int gradeIndex MEMBER gradeIndex FINAL)
    Q_PROPERTY(QList<drift::KeyValueEntry> params MEMBER params FINAL)
    Q_PROPERTY(QStringList animatedKeys MEMBER animatedKeys FINAL)
    Q_PROPERTY(QStringList modifiedGroups MEMBER modifiedGroups FINAL)
    Q_PROPERTY(QStringList modifiedHslBands MEMBER modifiedHslBands FINAL)
    Q_PROPERTY(bool lookMissing MEMBER lookMissing FINAL)
    Q_PROPERTY(QString lookLabel MEMBER lookLabel FINAL)
    Q_PROPERTY(QList<ColorTargetFinishing> finishing MEMBER finishing FINAL)
public:
    bool hasTarget = false;
    int selectionCount = 0;
    bool canApplyToAll = false;
    QString timelineGradeId;
    QString timelineGradeName;
    bool gradeEnabled = true;
    QString label;
    QString sourceClipId;
    bool hasGrade = false;
    int gradeIndex = -1;
    QList<drift::KeyValueEntry> params;
    QStringList animatedKeys;
    QStringList modifiedGroups;
    QStringList modifiedHslBands;
    bool lookMissing = false;
    QString lookLabel;
    QList<ColorTargetFinishing> finishing;
    Q_INVOKABLE QVariant param(const QString &key) const
    {
        for (const drift::KeyValueEntry &entry : params) {
            if (entry.key == key)
                return entry.value;
        }
        return {};
    }
    Q_INVOKABLE ColorTargetFinishing finishingEntry(const QString &id) const
    {
        for (const ColorTargetFinishing &entry : finishing) {
            if (entry.id == id)
                return entry;
        }
        ColorTargetFinishing absent;
        absent.id = id;
        return absent;
    }
    bool operator==(const ColorTarget &) const = default;
};

// Colour grading and looks, reached from QML as EditorState.color. The grade is one color.grade
// effect on the adjustment that hosts the selected clip's effects; finishing effects sit beside it.
class ColorController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(ColorTarget target READ target NOTIFY targetChanged FINAL)
    Q_PROPERTY(bool bypass READ bypass WRITE setBypass NOTIFY bypassChanged FINAL)
    Q_PROPERTY(QList<ColorLookEntry> looks READ looks NOTIFY looksChanged FINAL)
    Q_PROPERTY(int thumbnailSerial READ thumbnailSerial NOTIFY thumbnailSerialChanged FINAL)
    Q_PROPERTY(bool thumbnailsActive READ thumbnailsActive WRITE setThumbnailsActive NOTIFY thumbnailsActiveChanged FINAL)
    Q_PROPERTY(ScopesController *scopes READ scopes CONSTANT FINAL)

public:
    explicit ColorController(AppController *app, QObject *parent = nullptr);

    ColorTarget target() const { return m_target; }
    bool bypass() const { return m_bypass; }
    void setBypass(bool on);
    QList<ColorLookEntry> looks() const { return m_looks; }
    int thumbnailSerial() const { return m_thumbnailSerial; }
    bool thumbnailsActive() const { return m_thumbnailsActive; }
    void setThumbnailsActive(bool active);
    ScopesController *scopes() const { return m_scopes; }

    // A drag of grade params is one undo step: beginEdit .. commitEdit. The setters outside an
    // edit wrap themselves in one.
    Q_INVOKABLE void beginEdit(const QString &label);
    Q_INVOKABLE void setParam(const QString &key, double v);
    Q_INVOKABLE void setVec2(const QString &key, double x, double y);
    Q_INVOKABLE void setText(const QString &key, const QString &s);
    Q_INVOKABLE void commitEdit();
    Q_INVOKABLE void cancelEdit();

    Q_INVOKABLE void resetGroup(const QString &group);
    Q_INVOKABLE void resetGroups(const QStringList &groups);
    Q_INVOKABLE void resetHslBand(const QString &band, const QString &label);
    Q_INVOKABLE void resetAll();
    Q_INVOKABLE void setLook(const QString &id);
    Q_INVOKABLE void importLooks(const QList<QUrl> &urls);
    // Imports one .cube without a message and returns the new look id.
    [[nodiscard]] Expected<QString> importLookFile(const QString &path);
    Q_INVOKABLE int clipsUsingLook(const QString &id) const;
    Q_INVOKABLE void removeLook(const QString &id);
    Q_INVOKABLE void renameLook(const QString &id, const QString &name);

    Q_INVOKABLE QList<ColorFinishingEntry> finishingCatalog() const;
    Q_INVOKABLE QList<ColorFinishingParam> finishingParamSpecs(const QString &id) const;
    Q_INVOKABLE void toggleFinishing(const QString &id, bool on);
    Q_INVOKABLE void setFinishingEnabled(const QString &id, bool enabled);
    Q_INVOKABLE void beginFinishingEdit(const QString &id, const QString &label);
    Q_INVOKABLE void setFinishingParam(const QString &id, const QString &key, double v);
    Q_INVOKABLE void setFinishingColor(const QString &id, const QString &key, const QString &hex);

    Q_INVOKABLE int applyToAll(bool includeFinishing);
    Q_INVOKABLE void gradeWholeTimeline();
    Q_INVOKABLE void enableGrade();
    Q_INVOKABLE void selectTimelineGrade();
    Q_INVOKABLE void requestThumbnails();

    // AddonManager::kindChanged. Looks are the only kind this controller shows.
    void refreshForKind(const QString &kind);

signals:
    void targetChanged();
    void bypassChanged();
    void looksChanged();
    void thumbnailSerialChanged();
    void thumbnailsActiveChanged();

private:
    void refreshTarget();
    void publishTarget();
    void rebuildLooks();
    static void warmLook(const QString &id);
    void applyBypass();
    void resetParams(const QStringList &groups, const QString &undoText);

    bool locate(const QString &clipId, int *trackIndex, int *clipIndex) const;
    QString hostIdFor(const QString &clipId) const;
    ColorTarget buildTarget() const;

    bool editTarget(int *trackIndex, int *clipIndex) const;
    bool editKeyed(const QString &trackKey) const;
    void writeParam(const QString &key, double v);
    void writeVec2(const QString &key, double x, double y);
    void writeText(const QString &key, const QString &value);

    AppController *m_app = nullptr;
    LookThumbnailService *m_thumbs = nullptr;
    ScopesController *m_scopes = nullptr;
    QString m_sourceClipId;
    ColorTarget m_target;
    bool m_targetAnimated = false;
    QList<ColorLookEntry> m_looks;
    bool m_bypass = false;
    QString m_bypassedHostId;
    bool m_thumbnailsActive = false;
    int m_thumbnailSerial = 0;
    // The edit in progress: the host adjustment and the effect within it that params write to.
    bool m_editing = false;
    QString m_editHostId;
    QString m_editCatalogId;
    int m_editEffectIndex = -1;
};
