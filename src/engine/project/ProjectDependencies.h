#pragma once

#include "engine/project/ProjectBundle.h"

#include <QHash>
#include <QList>
#include <QString>

namespace drift {
class Project;
}

// What a project needs from outside its own document, in the shape ProjectBundle wants: every file
// it points at, and every addon that must be installed for it to render as saved.

namespace drift::bundle {

// Every external file the project references, in document order: source media first, then the
// derived artifacts (mattes, face tracks, depth maps). `embedded` is preset — derived
// artifacts are always embedded, source media follows `embedSource` — and callers may still flip
// source entries. Files a Lottie/SVG document loads from beside itself follow as extra entries
// with `resourceOf` set and their document's `embedded`; flip them together with it.
//
// Thumbnails and filmstrips are deliberately absent: they are cache renders regenerated on load.
//
// `packageRoot` is the folder the project carries its procedural packages in. Every package there
// is listed, one Package entry per file and always embedded, placed on the timeline or not: the
// bundle is the only place a .drift project keeps them.
QList<MediaEntry> collectMedia(const Project &project, bool embedSource, const QString &packageRoot = {});

// Addons that must be present for the project to render as saved. Resolved by tracing each catalog
// entry the project uses back to the install directory it came from, so an effect that ships with
// the build contributes nothing. A fonts addon carries the families the project uses from it
// (AddonRef::fontFamilies), so a machine without it can report them per family. Baked artifacts (subtitle cues, mattes, face tracks) create no
// dependency — the model that produced them is not needed again.
QList<AddonRef> collectAddons(const Project &project);

// One face of one family some text style in the project asks for: the block's font, each word
// role's, and the bold/italic a per-word override forces, across title clips, subtitle clips and
// every cue's own style pack, and the texts of the 3D scenes that clips show. `clips` names the clips that use the family, for messages.
struct FontUsage
{
    QString family;
    int weight = 400;
    bool italic = false;
    QStringList clips;
};
QList<FontUsage> collectFontUsage(const Project &project);

// The font files a bundle has to carry: every face of a user-imported or system family the project
// uses, as Font entries holding the file bytes. Catalog and addon fonts are not included — they
// come back through AddonRef. A font whose licence forbids embedding is skipped and its family
// listed in `notEmbedded`, as is any family whose file the platform will not hand over.
QList<MediaEntry> collectFonts(const Project &project, QStringList *notEmbedded);

struct MissingFont
{
    QString family;
    QStringList clips;
    // The not-installed addon a bundle recorded as providing this family; empty when no bundle
    // addon claims it (a family from neither an addon nor this machine, or a bundle older than 1.4).
    QString addonId;
    QString addonName;
};
// Families the project uses that no catalog, user or system font provides. `bundleAddons` are the
// addons a bundle named: a missing family one of them recorded in fontFamilies, while it is not
// installed, is attributed to it.
QList<MissingFont> collectMissingFonts(const Project &project, const QList<AddonRef> &bundleAddons = {});

// Installs the Font entries of an opened bundle (extracted under extractDir) as user fonts, unless
// this machine already has that face with identical bytes or a catalog font of that family.
// Returns the families that were imported. GUI thread: registers with QFontDatabase.
QStringList importBundledFonts(const QList<MediaEntry> &media, const QString &extractDir);

// Gathers the files behind `media` (as collectMedia returns them) under destDir, each in the
// subfolder `subfolders` names for its originalPath ("Other" when absent), and fills pathRemap
// with originalPath -> new path for the caller to relink. A Lottie/SVG document that loads files
// from beside itself gets a folder of its own so those keep their relative layout; they get no
// remap entry, as in a bundle.
//
// A name already taken in destDir is reused when its bytes hash the same, so collecting twice
// copies nothing, and otherwise the file lands under a " (2)" suffix — nothing there is ever
// overwritten. Files already inside destDir, missing files, 3D models, procedural package files
// (the project already carries those) and files an addon owns are left where they are.
//
// `move` renames where the filesystem allows and deletes the originals once everything has
// landed; a failure or a cancel undoes the renames and removes what this run created, so either
// the whole set is collected or the project's files are where they were. An original that cannot
// be deleted afterwards is counted in undeletedOriginals rather than failing the run: the project
// is already consistent with the new folder.
[[nodiscard]] Expected<> collectToFolder(const QList<MediaEntry> &media,
                                         const QHash<QString, QString> &subfolders,
                                         const QString &destDir, bool move,
                                         const ProgressFn &progress,
                                         QHash<QString, QString> *pathRemap,
                                         int *undeletedOriginals);

} // namespace drift::bundle
