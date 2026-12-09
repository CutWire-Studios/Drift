#pragma once

#include "core/base/Expected.h"
#include "core/base/Time.h"
#include "core/project/clip/Clip.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>

#include <optional>

// Multi-element title and lower-third templates: JSON recipes (presets/title-templates/*.json,
// user files under AppData) that expand into a handful of text and shape clips laid out on the
// canvas. Boxes are fractions of the canvas, text sizes fractions of the reference height, so a
// template follows the project's size; the clips it makes are ordinary ones and stay editable.

namespace drift {

struct TitleTemplateField
{
    QString key;
    QString label;
    QString text; // the placeholder the clip is made with
};

struct TitleTemplate
{
    QString id;
    QString label;
    QString category; // lower-third, title, chapter, call-to-action, quote, credits
    int order = 100;
    double durationSec = 5.0;
    QJsonArray elements;
    bool builtIn = true;
    QString path; // the file a user template was read from; empty for built-ins

    // A short digest of everything that changes how the template draws, for thumbnail cache keys.
    QString contentHash() const;
    // The editable text elements, in stacking order.
    QList<TitleTemplateField> fields() const;
    QJsonObject toJson() const;
    [[nodiscard]] static Expected<TitleTemplate> fromJson(const QJsonObject &o);
    [[nodiscard]] static Expected<TitleTemplate> fromJsonText(const QByteArray &text);
};

class TitleTemplateCatalog
{
public:
    static TitleTemplateCatalog &instance();

    QList<TitleTemplate> templates() const;
    std::optional<TitleTemplate> templateForId(const QString &id) const;
    // Built-in resources, then $DRIFT_TITLE_TEMPLATES (':'-separated dirs), then the user dir; later
    // roots override earlier ids.
    void reload();
    static QString userDir();
    // Where installed addons keep template packs; the app wires it to the addon registry because the
    // core library does not know about addons.
    void setAddonRootsProvider(QStringList (*provider)());

private:
    TitleTemplateCatalog() = default;
    void ensureLoaded() const;
    void loadDir(const QString &dir, bool builtIn) const;

    mutable bool m_loaded = false;
    mutable QList<TitleTemplate> m_templates;
    QStringList (*m_addonRoots)() = nullptr;
};

// The clips of one insertion, back to front (shapes behind the text drawn over them), all
// starting at startUs and loosely linked so they move together. `texts` replaces the placeholder
// of the fields it names. Ids are fresh; the caller puts each clip on a track of its type.
QList<Clip> instantiateTitleTemplate(const TitleTemplate &tpl, int canvasW, int canvasH, TimeUs startUs,
                                     const QMap<QString, QString> &texts = {});

// The reverse of instantiateTitleTemplate: text and shape clips (back to front) become a template.
// Boxes turn into canvas fractions, sizes into fractions of the reference height, starts into
// offsets from the earliest clip. Only what the recipe format holds survives: one solid fill, one
// shadow and one stroke per text, preset animation slots, no gradients, keyframes or rotation.
// Other clip types are skipped; nullopt when nothing usable is left.
std::optional<TitleTemplate> titleTemplateFromClips(const QList<Clip> &clips, int canvasW, int canvasH,
                                                    const QString &id, const QString &label,
                                                    const QString &category);

} // namespace drift
