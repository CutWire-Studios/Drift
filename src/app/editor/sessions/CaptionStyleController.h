#pragma once

#include "core/text/TextStyle.h"

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace drift {
struct Clip;
}

class AppController;

// The caption style gallery and its Customize panel, reached from QML as EditorState.captions.
// Applying a style to a subtitle clip or to chosen cues is one undo step; hover previews touch the
// project without one and are rolled back by endPreview() or by the apply that follows.
class CaptionStyleController : public QObject
{
    Q_OBJECT

public:
    explicit CaptionStyleController(AppController *app, QObject *parent = nullptr);

    Q_INVOKABLE QVariantList chips() const;
    // Gallery cells for a chip ("all", a tag, "mine", "addons"), narrowed by a search string.
    Q_INVOKABLE QVariantList styles(const QString &chip, const QString &search = QString()) const;
    Q_INVOKABLE QString appliedStyleId(int track, int clip) const;
    // An empty id is "No style": the plain subtitle look with no caption layout.
    Q_INVOKABLE bool applyStyle(int track, int clip, const QString &styleId);
    Q_INVOKABLE void previewStyle(int track, int clip, const QString &styleId);
    Q_INVOKABLE void endPreview();
    // Per-cue style: `cues` are cue indices; an empty styleId clears the cues' own style.
    Q_INVOKABLE int applyToCues(int track, int clip, const QVariantList &cues, const QString &styleId);

    // Auto emphasis (and, with emoji, one emoji per page) over cues fromCue..toCue (-1 = all), in
    // one undo step. Words a person or an agent set are locked and stay. Returns the words changed.
    Q_INVOKABLE int runEmphasis(int track, int clip, int fromCue = -1, int toCue = -1, bool emoji = false);

    Q_INVOKABLE QVariantMap customization(int track, int clip) const;
    Q_INVOKABLE void setCustomization(int track, int clip, const QVariantMap &patch);
    Q_INVOKABLE QString saveCustomization(int track, int clip, const QString &label);

signals:
    void appliedChanged();

private:
    drift::Clip *subtitleClip(int track, int clip) const;

    AppController *m_app = nullptr;
    QString m_previewClipId;
    drift::TextStyle m_previewBackup;
};
