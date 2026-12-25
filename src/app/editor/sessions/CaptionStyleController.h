#pragma once

#include "core/text/TextStyle.h"

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtCore/qobjectdefs.h>

namespace drift {
struct Clip;

struct CaptionChipView
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
public:
    QString id;
    QString label;
    bool operator==(const CaptionChipView &) const = default;
};

// One gallery cell. MCP list_caption_styles writes the same keys.
struct CaptionStyleCell
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString sampleText MEMBER sampleText FINAL)
    Q_PROPERTY(QStringList tags MEMBER tags FINAL)
    Q_PROPERTY(bool builtIn MEMBER builtIn FINAL)
    Q_PROPERTY(bool fromAddon MEMBER fromAddon FINAL)
    Q_PROPERTY(bool animated MEMBER animated FINAL)
public:
    QString id;
    QString label;
    QString sampleText;
    QStringList tags;
    bool builtIn = false;
    bool fromAddon = false;
    bool animated = false;
    bool operator==(const CaptionStyleCell &) const = default;
};

// The Customize panel's values for a subtitle clip's style; colours are #AARRGGBB, "" for a role
// with no colour of its own. A clip that is not a subtitle clip gives the defaults.
struct CaptionCustomization
{
    Q_GADGET
    Q_PROPERTY(QString textColor MEMBER textColor FINAL)
    Q_PROPERTY(QString activeColor MEMBER activeColor FINAL)
    Q_PROPERTY(bool activeBgEnabled MEMBER activeBgEnabled FINAL)
    Q_PROPERTY(QString activeBg MEMBER activeBg FINAL)
    Q_PROPERTY(QString emphasis1 MEMBER emphasis1 FINAL)
    Q_PROPERTY(QString emphasis2 MEMBER emphasis2 FINAL)
    Q_PROPERTY(QString emphasis3 MEMBER emphasis3 FINAL)
    Q_PROPERTY(QString chunking MEMBER chunking FINAL)
    Q_PROPERTY(int wordsPerLine MEMBER wordsPerLine FINAL)
    Q_PROPERTY(int linesPerPage MEMBER linesPerPage FINAL)
    Q_PROPERTY(int maxChars MEMBER maxChars FINAL)
    Q_PROPERTY(bool hidePunctuation MEMBER hidePunctuation FINAL)
    Q_PROPERTY(QString caseOverride MEMBER caseOverride FINAL)
    Q_PROPERTY(QString fontFamily MEMBER fontFamily FINAL)
    Q_PROPERTY(int fontWeight MEMBER fontWeight FINAL)
    Q_PROPERTY(int pixelSize MEMBER pixelSize FINAL)
    Q_PROPERTY(QString animationIn MEMBER animationIn FINAL)
    Q_PROPERTY(QString emoji MEMBER emoji FINAL)
    Q_PROPERTY(bool autoEmphasis MEMBER autoEmphasis FINAL)
    Q_PROPERTY(double positionY MEMBER positionY FINAL)
public:
    QString textColor;
    QString activeColor;
    bool activeBgEnabled = false;
    QString activeBg;
    QString emphasis1;
    QString emphasis2;
    QString emphasis3;
    QString chunking;
    int wordsPerLine = 0;
    int linesPerPage = 0;
    int maxChars = 0;
    bool hidePunctuation = false;
    QString caseOverride;
    QString fontFamily;
    int fontWeight = 0;
    int pixelSize = 0;
    QString animationIn;
    QString emoji;
    bool autoEmphasis = false;
    double positionY = -1.0;
    bool operator==(const CaptionCustomization &) const = default;
};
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

    Q_INVOKABLE QList<drift::CaptionChipView> chips() const;
    // Gallery cells for a chip ("all", a tag, "mine", "addons"), narrowed by a search string.
    Q_INVOKABLE QList<drift::CaptionStyleCell> styles(const QString &chip, const QString &search = QString()) const;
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

    Q_INVOKABLE drift::CaptionCustomization customization(int track, int clip) const;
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
