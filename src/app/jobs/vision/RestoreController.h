#pragma once

#include "core/base/Time.h"

#include <QObject>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <optional>
#include <utility>

class AppController;

namespace drift {
struct MediaAsset;

// A restore model: a decompression or upscaling model, built in or a custom .onnx file.
struct RestoreModel
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString task MEMBER task FINAL)
    Q_PROPERTY(int scale MEMBER scale FINAL)
    Q_PROPERTY(bool custom MEMBER custom FINAL)
    Q_PROPERTY(QStringList content MEMBER content FINAL)
    Q_PROPERTY(QString summary MEMBER summary FINAL)
    Q_PROPERTY(QString thumbnail MEMBER thumbnail FINAL)
    Q_PROPERTY(double secondsPerMegapixel MEMBER secondsPerMegapixel FINAL)
public:
    QString id;
    QString name;
    QString task;
    int scale = 1;
    bool custom = false;
    QStringList content;
    QString summary;
    QString thumbnail; // a URL, empty when the model has none
    double secondsPerMegapixel = 0.0;
    bool operator==(const RestoreModel &) const = default;
};

// Length and size of a restore target. All zero when the target is unknown.
struct RestoreTargetInfo
{
    Q_GADGET
    Q_PROPERTY(double seconds MEMBER seconds FINAL)
    Q_PROPERTY(int width MEMBER width FINAL)
    Q_PROPERTY(int height MEMBER height FINAL)
    Q_PROPERTY(double fps MEMBER fps FINAL)
public:
    double seconds = 0.0;
    int width = 0;
    int height = 0;
    double fps = 0.0;
    bool operator==(const RestoreTargetInfo &) const = default;
};

// How this machine's CPU compares with the one the models were measured on.
struct RestoreSpeed
{
    Q_GADGET
    Q_PROPERTY(double factor MEMBER factor FINAL)
    Q_PROPERTY(bool calibrated MEMBER calibrated FINAL)
public:
    double factor = 1.0;
    bool calibrated = false;
    bool operator==(const RestoreSpeed &) const = default;
};

// The enhance window's before/after frames. Sizes are zero until a frame has decoded.
struct RestorePreviewState
{
    Q_GADGET
    Q_PROPERTY(int revision MEMBER revision FINAL)
    Q_PROPERTY(int width MEMBER width FINAL)
    Q_PROPERTY(int height MEMBER height FINAL)
    Q_PROPERTY(int enhancedWidth MEMBER enhancedWidth FINAL)
    Q_PROPERTY(int enhancedHeight MEMBER enhancedHeight FINAL)
    Q_PROPERTY(bool loading MEMBER loading FINAL)
public:
    int revision = 0;
    int width = 0;
    int height = 0;
    int enhancedWidth = 0;
    int enhancedHeight = 0;
    bool loading = false;
    bool operator==(const RestorePreviewState &) const = default;
};

// The newest restore or restore-preview job for a target. All empty or zero when there is none.
struct RestoreJob
{
    Q_GADGET
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(bool active MEMBER active FINAL)
    Q_PROPERTY(double progress MEMBER progress FINAL)
    Q_PROPERTY(QString status MEMBER status FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
public:
    QString kind;
    bool active = false;
    double progress = 0.0;
    QString status;
    QString error;
    bool operator==(const RestoreJob &) const = default;
};
}

// Video restore and enhance (decompression and upscaling models), reached from QML as EditorState.restore.
class RestoreController : public QObject
{
    Q_OBJECT

public:
    explicit RestoreController(AppController *app, QObject *parent = nullptr);

    // Restore models (compression removal, upscaling), installed addons and custom .onnx files:
    // [{id, name, task: "decompress"|"upscale", scale, custom}].
    Q_INVOKABLE QList<drift::RestoreModel> models();
    // The folder custom restore models are read from, created if missing.
    Q_INVOKABLE QString modelsFolder();
    // The enhance window works on a target: a clip id (its used source range) or a bin video's
    // asset id (the whole file).
    //
    // Runs the target through an optional decompression model, then an optional upscaler, into a
    // new bin item beside its media, as a JobRegistry "restore" job targeting that id. Either
    // model id may be empty, not both. Returns the job id, or empty when it could not start (the
    // reason goes to lastMessage).
    Q_INVOKABLE QString run(const QString &targetId, const QString &decompressModel,
                            const QString &upscaleModel);
    Q_INVOKABLE void cancel(const QString &targetId);
    // {active, progress, status, error, kind} of the newest restore or restore-preview job for a
    // target; empty if there is none.
    Q_INVOKABLE drift::RestoreJob job(const QString &targetId) const;
    // The enhance window's before/after. Decodes the frame `offsetSeconds` into the target at
    // source resolution as image://segment/restore-original, dropping any result. Calls made
    // while a decode runs collapse into the newest, so it can follow a dragged slider.
    Q_INVOKABLE void setPreviewFrame(const QString &targetId, double offsetSeconds);
    // Runs the models over that frame as a JobRegistry "restore-preview" job; the result becomes
    // image://segment/restore-enhanced. Returns the job id, or empty when it could not start.
    Q_INVOKABLE QString preview(const QString &targetId, const QString &decompressModel,
                                const QString &upscaleModel);
    // {seconds, width, height (upright), fps} of a target.
    Q_INVOKABLE drift::RestoreTargetInfo targetInfo(const QString &targetId) const;
    // {factor, calibrated}: how this machine's CPU compares with the one the models'
    // secondsPerMegapixel were measured on. Each preview run refines it.
    Q_INVOKABLE drift::RestoreSpeed speed() const;
    // {revision, width, height, enhancedWidth, enhancedHeight, loading}
    Q_INVOKABLE drift::RestorePreviewState previewState() const;
    Q_INVOKABLE void endPreview();

signals:
    void jobChanged(const QString &targetId);
    void previewChanged();

private:
    struct RestoreSource
    {
        QString path;
        drift::TimeUs srcIn = 0;
        drift::TimeUs srcOut = 0;
        int rotationCorrection = 0;
        const drift::MediaAsset *asset = nullptr;
    };
    // A clip id or asset id resolved to the video it reads; nullopt when it is neither.
    std::optional<RestoreSource> source(const QString &targetId) const;
    void calibrateSpeed(const QStringList &modelIds, double megapixels, double seconds);

    AppController *m_app = nullptr;
    // Enhance window preview. The generation drops a frame decode or model run that finishes
    // after the frame has moved on.
    int m_previewRevision = 0;
    quint64 m_previewGeneration = 0;
    bool m_frameLoading = false;
    QSize m_originalSize;
    QSize m_enhancedSize;
    bool m_decodeBusy = false;
    std::optional<std::pair<QString, double>> m_pendingFrame;
};
