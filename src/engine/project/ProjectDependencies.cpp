#include "engine/project/ProjectDependencies.h"

#include "engine/addons/AddonRegistry.h"
#include "engine/packages/animations/AnimationCatalog.h"
#include "engine/packages/audio/AudioEffectCatalog.h"
#include "engine/encode/writers/AudioFileWriter.h"
#include "engine/packages/effects/EffectCatalog.h"
#include "engine/packages/assets/FontCatalog.h"
#include "engine/packages/looks/LookCatalog.h"
#include "engine/encode/MediaEditor.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/packages/procedurals/ProceduralPackageStore.h"
#include "engine/packages/transitions/TransitionCatalog.h"
#include "core/project/media/ImageSequence.h"
#include "core/project/Project.h"
#include "core/text/CaptionPages.h"

#include <algorithm>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QXmlStreamReader>

namespace drift::bundle {
namespace {

// Emoji clips point at a raster under <AppData>/emoji that EmojiCatalog re-renders from the glyph
// sequence on load, so bundling it would ship a file the loader immediately replaces.
QString emojiCacheDir()
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return base.isEmpty() ? QString() : QDir(base).filePath(QStringLiteral("emoji"));
}

bool isUnder(const QString &path, const QString &dir)
{
    if (path.isEmpty() || dir.isEmpty())
        return false;
    const QString root = QDir::cleanPath(dir);
    return QDir::cleanPath(path).startsWith(root + QLatin1Char('/'));
}

// A reference the renderer resolves against the document's directory (SkiaVectorResources), as an
// absolute path, or empty when it is inline, remote, or would climb out of that directory.
QString documentRelativeFile(const QString &documentDir, const QString &dir, const QString &name)
{
    if (name.isEmpty() || name.startsWith(QLatin1String("data:")) || name.contains(QLatin1String("://"))
        || dir.contains(QLatin1String("://")))
        return {};
    QString rel = QDir::cleanPath(dir + QLatin1Char('/') + name);
    while (rel.startsWith(QLatin1Char('/')))
        rel.remove(0, 1);
    if (rel.isEmpty() || rel.startsWith(QLatin1String("..")) || QFileInfo(rel).isAbsolute())
        return {};
    const QString path = QDir(documentDir).filePath(rel);
    return QFileInfo(path).isFile() ? path : QString();
}

// The files a Lottie or SVG document loads from beside itself: Lottie image assets ("u" + "p")
// and font files ("fPath"), SVG <image> hrefs. A .lottie import unpacks its images next to the
// JSON exactly this way.
QStringList documentResources(const QString &documentPath)
{
    const QString suffix = QFileInfo(documentPath).suffix().toLower();
    if (suffix != QLatin1String("json") && suffix != QLatin1String("svg"))
        return {};
    QFile file(documentPath);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QString dir = QFileInfo(documentPath).absolutePath();
    QStringList out;

    if (suffix == QLatin1String("json")) {
        const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
        for (const QJsonValue &value : root.value(QStringLiteral("assets")).toArray()) {
            const QJsonObject asset = value.toObject();
            if (asset.value(QStringLiteral("e")).toInt() == 1)
                continue;
            out.append(documentRelativeFile(dir, asset.value(QStringLiteral("u")).toString(),
                                            asset.value(QStringLiteral("p")).toString()));
        }
        const QJsonArray fonts =
            root.value(QStringLiteral("fonts")).toObject().value(QStringLiteral("list")).toArray();
        for (const QJsonValue &value : fonts)
            out.append(documentRelativeFile(dir, QString(),
                                            value.toObject().value(QStringLiteral("fPath")).toString()));
    } else {
        QXmlStreamReader xml(&file);
        while (!xml.atEnd()) {
            if (xml.readNext() != QXmlStreamReader::StartElement || xml.name() != QLatin1String("image"))
                continue;
            for (const QXmlStreamAttribute &attribute : xml.attributes()) {
                if (attribute.name() == QLatin1String("href"))
                    out.append(documentRelativeFile(dir, QString(), attribute.value().toString()));
            }
        }
    }
    out.removeAll(QString());
    return out;
}

void addAddon(const addon::InstalledAddon *installed, const QString &kind,
              QList<AddonRef> *out, QHash<QString, qsizetype> *seen)
{
    if (!installed)
        return;

    const auto existing = seen->constFind(installed->id);
    if (existing != seen->constEnd()) {
        AddonRef &ref = (*out)[existing.value()];
        if (!kind.isEmpty() && !ref.kinds.contains(kind))
            ref.kinds.append(kind);
        return;
    }

    AddonRef ref;
    ref.id = installed->id;
    ref.version = installed->version;
    ref.name = installed->name;
    if (kind.isEmpty()) {
        // Path-derived hits know the addon but not which of its kinds they came from.
        for (const addon::InstalledProvide &provide : installed->provides) {
            if (!ref.kinds.contains(provide.kind))
                ref.kinds.append(provide.kind);
        }
    } else {
        ref.kinds.append(kind);
    }
    seen->insert(ref.id, out->size());
    out->append(ref);
}

QByteArray fileSha256(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(&file);
    return hash.result();
}

bool sameBytes(const QString &a, const QString &b)
{
    return QFileInfo(a).size() == QFileInfo(b).size() && fileSha256(a) == fileSha256(b);
}

// "clip.mp4", "clip (2).mp4", "clip (3).mp4", ...
QString numberedName(const QString &name, int n)
{
    if (n < 2)
        return name;
    const QFileInfo info(name);
    const QString stem = QStringLiteral("%1 (%2)").arg(info.completeBaseName()).arg(n);
    return info.suffix().isEmpty() ? stem : stem + QLatin1Char('.') + info.suffix();
}

} // namespace

QList<MediaEntry> collectMedia(const Project &project, bool embedSource, const QString &packageRoot)
{
    const QString denoiseDir = denoiseCacheDir();
    // Stabilized renders made before they were written as project media; on load they become
    // bin assets that still live in this cache directory.
    const QString stabilizationDir = stabilizationCacheDir();
    const QString emojiDir = emojiCacheDir();
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QString projectMediaDir = base.isEmpty() ? QString() : QDir(base).filePath(QStringLiteral("projects"));

    QList<MediaEntry> media;
    QSet<QString> seen;

    const auto appendEntry = [&](const QString &path, const QString &resourceOf, MediaRole role,
                                 bool embedded) {
        const QString key = resourceOf + QLatin1Char('\n') + path;
        if (path.isEmpty() || seen.contains(key))
            return false;
        seen.insert(key);
        MediaEntry entry;
        entry.originalPath = path;
        entry.resourceOf = resourceOf;
        entry.role = role;
        entry.embedded = embedded;
        media.append(entry);
        return true;
    };
    const auto append = [&](const QString &path, MediaRole role, bool embedded) {
        if (!appendEntry(path, QString(), role, embedded) || role != MediaRole::Source)
            return;
        // A sequence's frames are its resources: they keep their names, so the pattern still matches.
        if (const auto sequence = parseImageSequencePath(path)) {
            for (const QString &frame : imageSequenceFrames(*sequence))
                appendEntry(frame, path, MediaRole::Source, embedded);
            return;
        }
        for (const QString &resource : documentResources(path))
            appendEntry(resource, path, MediaRole::Source, embedded);
    };
    const auto appendTextures = [&](const QList<TextShadingLayer> &layers) {
        for (const TextShadingLayer &layer : layers)
            append(layer.paint.texture.path, MediaRole::Source, embedSource);
    };

    for (const QString &id : project.assetOrder()) {
        const MediaAsset *asset = project.asset(id);
        if (!asset || isUnder(asset->path, emojiDir))
            continue;
        // Post-process results in swept cache directories, and Drift's own media edits under
        // <AppData>/projects (conversions, crops, restores, stabilized renders), travel with the project.
        append(asset->path, MediaRole::Source,
               embedSource || isUnder(asset->path, denoiseDir)
                   || isUnder(asset->path, stabilizationDir)
                   || isUnder(asset->path, projectMediaDir));
    }

    QList<Track> allTracks;
    project.forEachTrackList([&](const QList<Track> &tracks) { allTracks.append(tracks); });

    for (const Track &track : allTracks) {
        for (const Clip &clip : track.clips) {
            if (!clip.emoji.isEmpty() || isUnder(clip.path, emojiDir))
                continue;
            // Clips carry their own copy of the asset path; a text or shape clip has none.
            append(clip.path, MediaRole::Source,
                   embedSource || isUnder(clip.path, denoiseDir)
                       || isUnder(clip.path, stabilizationDir)
                       || isUnder(clip.path, projectMediaDir));
        }
    }

    for (const Track &track : allTracks) {
        for (const Clip &clip : track.clips) {
            // Masks live on adjustment clips, which this flat walk already covers.
            append(clip.mask.mediaPath, MediaRole::Matte, true);
            append(clip.mask.mediaFgrPath, MediaRole::Matte, true);
            for (const QString &patch : clip.mask.mediaPatches)
                append(patch, MediaRole::Matte, true);
            append(clip.faceTrackPath, MediaRole::FaceTrack, true);
            append(clip.depthPath, MediaRole::Depth, true);
            for (const VectorSlotValue &slot : clip.vector.slotValues) {
                if (slot.type == VectorSlotValue::Type::Image)
                    append(slot.image, MediaRole::Source, embedSource);
            }
            appendTextures(clip.textStyle.layers);
            appendTextures(clip.shapeStyle.layers);
            for (const Effect &effect : clip.effects) {
                const EffectPresetEntry *def = effectDefForId(effect.catalogId);
                if (!def)
                    continue;
                for (const drift::EffectParamSpec &spec : def->meta.parameters) {
                    if (!spec.isFilePath())
                        continue;
                    // Read from effect.parameters directly — keyframes never apply to file params.
                    const QString modelPath = effect.parameters.value(spec.key).toString();
                    if (modelPath.isEmpty())
                        continue;
                    // Always embed: a model is small, and relying on the addon ref means opening
                    // on a machine without the pack silently renders a bare head.
                    append(modelPath, MediaRole::Model3d, true);
                }
            }
        }
    }

    for (const QString &dir : ProceduralPackageStore::packageDirs(packageRoot)) {
        const auto files = ProceduralPackageStore::packageFiles(dir);
        if (!files)
            continue;
        for (const QFileInfo &file : *files) {
            if (!appendEntry(file.absoluteFilePath(), QString(), MediaRole::Package, true))
                continue;
            // What an edit of a 3D scene writes: the bundle is written on a worker, and an edit in the
            // meantime must not leave it a graph beside another version's script.
            const QString suffix = file.suffix().toLower();
            if (suffix == QLatin1String("json") || suffix == QLatin1String("lua")) {
                if (QFile source(file.absoluteFilePath()); source.open(QIODevice::ReadOnly))
                    media.last().data = source.readAll();
            }
            media.last().fileName = ProceduralPackageStore::folderName() + QLatin1Char('/') + QFileInfo(dir).fileName()
                + QLatin1Char('/') + file.fileName();
        }
    }

    return media;
}

QList<AddonRef> collectAddons(const Project &project)
{
    QList<AddonRef> addons;
    QHash<QString, qsizetype> seen;

    const auto addForPath = [&](const QString &path, const QString &kind) {
        addAddon(addon::addonForPath(path), kind, &addons, &seen);
    };

    bool usesEmoji = false;
    bool usesPdf = false;

    QList<Track> allTracks;
    project.forEachTrackList([&](const QList<Track> &tracks) { allTracks.append(tracks); });
    for (const Track &track : allTracks) {
        for (const Clip &clip : track.clips) {
            for (const Effect &effect : clip.effects) {
                if (const EffectPresetEntry *def = effectDefForId(effect.catalogId)) {
                    addForPath(def->gpu.packageDir, QStringLiteral("effects"));
                    for (const drift::EffectParamSpec &spec : def->meta.parameters) {
                        if (!spec.isFilePath())
                            continue;
                        const QString modelPath = effect.parameters.value(spec.key).toString();
                        if (!modelPath.isEmpty())
                            addForPath(modelPath, QStringLiteral("face-props"));
                    }
                    for (const drift::EffectParamSpec &spec : def->meta.parameters) {
                        if (spec.type != drift::EffectParamType::Lut)
                            continue;
                        const QString look = effect.parameters.value(spec.key).toString();
                        if (!look.isEmpty())
                            addForPath(drift::lookCubePathForId(look), QStringLiteral("looks"));
                    }
                }
            }
            for (const Effect &effect : clip.audioEffects) {
                if (const AudioEffectEntry *def = audioEffectDefForId(effect.catalogId))
                    addForPath(def->packageDir, QStringLiteral("audio-effects"));
            }
            if (clip.type == ClipType::Text || clip.type == ClipType::Subtitle) {
                const TextAnimationSet &textAnim = clip.textStyle.animation;
                for (const TextAnimationSlot *slot : {&textAnim.in, &textAnim.loop, &textAnim.out}) {
                    if (const AnimationPresetEntry *def = animationDefForId(shaderTextAnimationPackageId(slot->presetId)))
                        addForPath(def->gpu.packageDir, QStringLiteral("animations"));
                }
            }
            if (clip.type == ClipType::Procedural)
                addForPath(proceduralForId(clip.procedural.packageId, project.id()).packageDir, QStringLiteral("procedurals"));
            // Stickers are image clips whose file lives inside the pack that provided them; user
            // media resolves to no addon at all, so this is a cheap miss for ordinary clips.
            addForPath(clip.path, QString());
            for (const ClipAnimation *anim : {&clip.animIn, &clip.animOut}) {
                if (const AnimationPresetEntry *def = animationDefForId(anim->kindId))
                    addForPath(def->gpu.packageDir, QStringLiteral("animations"));
            }
            usesEmoji = usesEmoji || !clip.emoji.isEmpty();
            usesPdf = usesPdf || clip.type == ClipType::Pdf;
        }
        for (const Transition &transition : track.transitions) {
            if (const TransitionPresetEntry *def = transitionDefForId(transition.kindId))
                addForPath(def->gpu.packageDir, QStringLiteral("transitions"));
        }
    }

    for (const FontUsage &usage : collectFontUsage(project)) {
        const FontFamilyEntry *font = fontFamilyForName(usage.family);
        const addon::InstalledAddon *installed = font ? addon::addonForPath(font->packageDir) : nullptr;
        if (!installed)
            continue;
        addAddon(installed, QStringLiteral("fonts"), &addons, &seen);
        QStringList &families = addons[seen.value(installed->id)].fontFamilies;
        if (!families.contains(font->family))
            families.append(font->family);
    }

    // The raster is regenerated from the glyph sequence on load, which needs the font back.
    if (usesEmoji) {
        for (const QString &root : addon::addonRootsForKind(QStringLiteral("emoji-font")))
            addForPath(root, QStringLiteral("emoji-font"));
    }

    // The library is not a path any clip points into, so find it by the kind it provides.
    if (usesPdf) {
        for (const addon::InstalledAddon &installed : addon::installedAddons()) {
            const bool provides = std::any_of(
                installed.provides.cbegin(), installed.provides.cend(),
                [](const addon::InstalledProvide &p) { return p.kind == QLatin1String("pdfium"); });
            if (provides) {
                addAddon(&installed, QStringLiteral("pdfium"), &addons, &seen);
                break;
            }
        }
    }

    return addons;
}

QList<FontUsage> collectFontUsage(const Project &project)
{
    QList<FontUsage> usages;
    QHash<QString, int> index;

    const auto addUsage = [&](const QString &label, const QString &family, int weight, bool italic) {
        if (family.trimmed().isEmpty())
            return;
        weight = qBound(1, weight, 1000);
        const QString key = family.toLower() + QLatin1Char('|') + QString::number(weight)
                            + (italic ? QLatin1String("|i") : QLatin1String());
        auto it = index.find(key);
        if (it == index.end()) {
            it = index.insert(key, int(usages.size()));
            usages.append({family, weight, italic, {}});
        }
        QStringList &clips = usages[it.value()].clips;
        if (!clips.contains(label))
            clips.append(label);
    };

    QList<Track> allTracks;
    project.forEachTrackList([&](const QList<Track> &tracks) { allTracks.append(tracks); });
    for (const Track &track : allTracks) {
        for (const Clip &clip : track.clips) {
            if (clip.type == ClipType::Procedural) {
                const QString name = clip.label.isEmpty() ? clip.name : clip.label;
                for (const ProceduralText &text : proceduralForId(clip.procedural.packageId, project.id()).texts)
                    addUsage(name.isEmpty() ? clip.id : name, text.font, text.weight, text.italic);
                continue;
            }
            if (clip.type != ClipType::Text && clip.type != ClipType::Subtitle)
                continue;
            QString label = clip.label.isEmpty() ? clip.name : clip.label;
            if (label.isEmpty())
                label = clip.type == ClipType::Subtitle ? QCoreApplication::translate("ProjectDependencies", "Captions") : clip.textContent.simplified().left(32);
            if (label.isEmpty())
                label = clip.id;

            const auto add = [&](const QString &family, int weight, bool italic) {
                addUsage(label, family, weight, italic);
            };
            const auto addStyle = [&](const TextStyle &style, const QList<CueWord> &words) {
                add(style.fontFamily, style.fontWeight, style.italic);
                for (int role = 0; role < kWordRoleCount; ++role) {
                    const WordRoleStyle rs = textRoleStyle(style, role);
                    if (rs.fontFamily.isEmpty() && rs.weight <= 0 && rs.italic < 0)
                        continue;
                    add(rs.fontFamily.isEmpty() ? style.fontFamily : rs.fontFamily,
                        rs.weight > 0 ? rs.weight : style.fontWeight,
                        rs.italic >= 0 ? rs.italic == 1 : style.italic);
                }
                for (const CueWord &word : words) {
                    if (!word.style || (!word.style->bold && !word.style->italic))
                        continue;
                    const WordRoleStyle rs = textRoleStyle(style, qMax(word.role, 0));
                    const int weight = word.style->bold ? 700 : rs.weight > 0 ? rs.weight : style.fontWeight;
                    const bool italic = word.style->italic || (rs.italic >= 0 ? rs.italic == 1 : style.italic);
                    add(rs.fontFamily.isEmpty() ? style.fontFamily : rs.fontFamily, weight, italic);
                }
            };

            addStyle(clip.textStyle, {});
            if (clip.type == ClipType::Subtitle) {
                for (const SubtitleCue &cue : clip.subtitleCues)
                    addStyle(captionCueStyle(clip.textStyle, cue), cue.words);
            }
        }
    }
    return usages;
}

QList<MediaEntry> collectFonts(const Project &project, QStringList *notEmbedded)
{
    QList<MediaEntry> media;
    for (const FontUsage &usage : collectFontUsage(project)) {
        const FontOrigin origin = fontOrigin(usage.family);
        if (origin != FontOrigin::User && origin != FontOrigin::System)
            continue;
        const std::optional<EmbeddableFont> font = embeddableFontFile(usage.family, usage.weight, usage.italic);
        if (!font || font->restricted) {
            if (notEmbedded && !notEmbedded->contains(usage.family))
                notEmbedded->append(usage.family);
            continue;
        }
        MediaEntry entry;
        entry.originalPath = QStringLiteral("font:%1|%2|%3").arg(usage.family).arg(usage.weight).arg(usage.italic);
        entry.fileName = QStringLiteral("font.") + font->suffix;
        entry.role = MediaRole::Font;
        entry.embedded = true;
        entry.family = usage.family;
        entry.weight = usage.weight;
        entry.italic = usage.italic;
        entry.fontSource = origin == FontOrigin::User ? QStringLiteral("user") : QStringLiteral("system");
        entry.ttcIndex = font->ttcIndex;
        entry.data = font->bytes;
        media.append(entry);
    }
    return media;
}

QList<MissingFont> collectMissingFonts(const Project &project, const QList<AddonRef> &bundleAddons)
{
    QList<MissingFont> missing;
    for (const FontUsage &usage : collectFontUsage(project)) {
        if (fontOrigin(usage.family) != FontOrigin::Missing)
            continue;
        const auto it = std::find_if(missing.begin(), missing.end(), [&](const MissingFont &m) {
            return m.family.compare(usage.family, Qt::CaseInsensitive) == 0;
        });
        if (it == missing.end()) {
            MissingFont font{usage.family, usage.clips, {}, {}};
            for (const AddonRef &addon : bundleAddons) {
                const bool provides = std::any_of(addon.fontFamilies.cbegin(), addon.fontFamilies.cend(),
                    [&](const QString &family) { return family.compare(usage.family, Qt::CaseInsensitive) == 0; });
                if (provides && !addon::installedAddon(addon.id)) {
                    font.addonId = addon.id;
                    font.addonName = addon.name.isEmpty() ? addon.id : addon.name;
                    break;
                }
            }
            missing.append(font);
            continue;
        }
        for (const QString &clip : usage.clips) {
            if (!it->clips.contains(clip))
                it->clips.append(clip);
        }
    }
    return missing;
}

QStringList importBundledFonts(const QList<MediaEntry> &media, const QString &extractDir)
{
    QStringList imported;
    QSet<QString> done;
    for (const MediaEntry &entry : media) {
        if (entry.role != MediaRole::Font || !entry.embedded || entry.family.isEmpty())
            continue;
        if (fontFamilyForName(entry.family))
            continue;
        const QString path = QDir(extractDir).filePath(entry.fileName);
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QByteArray bytes = file.readAll();
        file.close();
        if (const auto have = embeddableFontFile(entry.family, entry.weight, entry.italic)) {
            if (QCryptographicHash::hash(have->bytes, QCryptographicHash::Sha256)
                == QCryptographicHash::hash(bytes, QCryptographicHash::Sha256))
                continue;
        }
        if (done.contains(entry.fileName))
            continue;
        done.insert(entry.fileName);
        // A font that will not import stays missing, which the missing-fonts report then shows.
        const Expected<QStringList> families = importUserFontFile(path);
        if (!families)
            continue;
        for (const QString &family : *families) {
            if (!imported.contains(family))
                imported.append(family);
        }
    }
    return imported;
}

Expected<> collectToFolder(const QList<MediaEntry> &media, const QHash<QString, QString> &subfolders,
                           const QString &destDir, bool move, const ProgressFn &progress,
                           QHash<QString, QString> *pathRemap, int *undeletedOriginals)
{
    const QString root = QDir::cleanPath(destDir);

    const auto collectable = [&root](const MediaEntry &entry) {
        const auto sequence = parseImageSequencePath(entry.originalPath);
        const QString backing =
            sequence ? imageSequenceFramePath(*sequence, sequence->start) : entry.originalPath;
        return entry.role != MediaRole::Model3d && entry.role != MediaRole::Package && QFileInfo(backing).isFile()
               && !isUnder(entry.originalPath, root) && !addon::addonForPath(entry.originalPath);
    };

    QHash<QString, QStringList> resourcesOf;
    QList<MediaEntry> files;
    for (const MediaEntry &entry : media) {
        if (!entry.resourceOf.isEmpty())
            resourcesOf[entry.resourceOf].append(entry.originalPath);
        else if (collectable(entry))
            files.append(entry);
    }

    qint64 total = 0;
    for (const MediaEntry &entry : files) {
        total += QFileInfo(entry.originalPath).size();
        for (const QString &resource : resourcesOf.value(entry.originalPath))
            total += QFileInfo(resource).size();
    }

    // Where each file this run has placed now lives. A move renames the original away, so a file
    // needed a second time (an image both in the bin and inside a Lottie) is read from here.
    QHash<QString, QString> placed;
    QList<QPair<QString, QString>> renamed;
    QStringList created;
    QSet<QString> originalsToDelete;
    QHash<QString, QString> remap;
    qint64 done = 0;

    const auto current = [&placed](const QString &source) { return placed.value(source, source); };

    const auto rollback = [&]() {
        for (auto it = renamed.crbegin(); it != renamed.crend(); ++it)
            QFile::rename(it->second, it->first);
        for (const QString &path : created)
            QFile::remove(path);
    };

    const auto copyFile = [&](const QString &from, const QString &to) -> Expected<> {
        QFile in(from);
        if (!in.open(QIODevice::ReadOnly))
            return std::unexpected(QCoreApplication::translate("ProjectBundle", "Couldn’t read %1")
                            .arg(QDir::toNativeSeparators(from)));
        QSaveFile out(to);
        if (!out.open(QIODevice::WriteOnly))
            return std::unexpected(QCoreApplication::translate("ProjectBundle", "Couldn’t write %1")
                            .arg(QDir::toNativeSeparators(to)));
        QByteArray buffer(1 << 20, Qt::Uninitialized);
        while (!in.atEnd()) {
            const qint64 read = in.read(buffer.data(), buffer.size());
            if (read < 0 || out.write(buffer.constData(), read) != read)
                return std::unexpected(QCoreApplication::translate("ProjectBundle", "Couldn’t write %1")
                                .arg(QDir::toNativeSeparators(to)));
            done += read;
            if (progress && !progress(done, total))
                return std::unexpected(QCoreApplication::translate("ProjectBundle", "Cancelled"));
        }
        if (!out.commit())
            return std::unexpected(QCoreApplication::translate("ProjectBundle", "Couldn’t write %1")
                            .arg(QDir::toNativeSeparators(to)));
        created.append(to);
        return {};
    };

    const auto transfer = [&](const QString &source, const QString &target) -> Expected<> {
        const qint64 size = QFileInfo(current(source)).size();
        if (QFileInfo::exists(target)) {
            // Chosen only when the bytes match: the file is already here.
            done += size;
        } else {
            if (!QDir().mkpath(QFileInfo(target).absolutePath()))
                return std::unexpected(QCoreApplication::translate("ProjectBundle", "Couldn’t create %1")
                                .arg(QDir::toNativeSeparators(QFileInfo(target).absolutePath())));
            if (move && !placed.contains(source) && QFile::rename(source, target)) {
                renamed.append({source, target});
                done += size;
            } else if (const auto copied = copyFile(current(source), target); !copied) {
                return copied;
            }
        }
        if (move && !placed.contains(source))
            originalsToDelete.insert(source);
        placed.insert(source, placed.value(source, target));
        if (progress && !progress(done, total))
            return std::unexpected(QCoreApplication::translate("ProjectBundle", "Cancelled"));
        return {};
    };

    for (const MediaEntry &entry : files) {
        const QString source = entry.originalPath;
        const QString folder = QDir(root).filePath(subfolders.value(source, QStringLiteral("Other")));
        // A sequence moves as its frames alone, under a folder named for its pattern.
        const auto sequence = parseImageSequencePath(source);
        const QString documentFile = sequence ? sequence->pattern : source;
        const QString name = QFileInfo(documentFile).fileName();
        const QStringList resources = resourcesOf.value(source);
        QString mainTarget;

        // Pairs of (source, target) that must land together; target names are picked so that
        // every one is either free or already holds the same bytes.
        QList<QPair<QString, QString>> pairs;
        for (int n = 1;; ++n) {
            pairs.clear();
            if (resources.isEmpty() && !sequence) {
                mainTarget = QDir(folder).filePath(numberedName(name, n));
                pairs.append({source, mainTarget});
            } else {
                const QDir own(QDir(folder).filePath(
                    numberedName(sequence ? imageSequenceFolderName(*sequence)
                                                      : QFileInfo(documentFile).completeBaseName(),
                                 n)));
                const QDir documentDir = QFileInfo(documentFile).absoluteDir();
                mainTarget = own.filePath(name);
                if (!sequence)
                    pairs.append({source, mainTarget});
                for (const QString &resource : resources)
                    pairs.append({resource, own.filePath(documentDir.relativeFilePath(resource))});
            }
            const bool fits = std::all_of(pairs.cbegin(), pairs.cend(), [&](const auto &pair) {
                return !QFileInfo::exists(pair.second) || sameBytes(current(pair.first), pair.second);
            });
            if (fits)
                break;
        }

        for (const auto &pair : pairs) {
            if (const auto transferred = transfer(pair.first, pair.second); !transferred) {
                rollback();
                return transferred;
            }
        }
        if (sequence) {
            ImageSequence moved = *sequence;
            moved.pattern = mainTarget;
            remap.insert(source, imageSequencePath(moved));
        } else {
            remap.insert(source, mainTarget);
        }
    }

    int undeleted = 0;
    for (const QString &original : originalsToDelete) {
        if (QFileInfo::exists(original) && !QFile::remove(original))
            ++undeleted;
    }
    if (undeletedOriginals)
        *undeletedOriginals = undeleted;
    if (pathRemap)
        *pathRemap = remap;
    return {};
}

} // namespace drift::bundle
