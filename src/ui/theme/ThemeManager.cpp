#include "ui/theme/ThemeManager.h"
#include "ui/theme/ThemeTokens.h"

#include "core/base/Json.h"
#include "core/base/ZipArchive.h"
#include "engine/platform/AndroidUri.h"

#include <algorithm>
#include <mutex>
#include <cmath>
#include <memory>

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QJSEngine>
#include <QQmlEngine>
#include <QtQml/qqml.h>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>

namespace {

constexpr auto kDarkResource = ":/themes/dark.json";
constexpr auto kLightResource = ":/themes/light.json";

struct BuiltinTheme {
    const char *id;
    const char *resource;
};

constexpr BuiltinTheme kBuiltinThemes[] = {
    {"dark", kDarkResource},
    {"light", kLightResource},
    {"graphite", ":/themes/graphite.json"},
    {"frost", ":/themes/frost.json"},
};

QString builtinResource(const QString &id)
{
    for (const BuiltinTheme &theme : kBuiltinThemes) {
        if (id == QLatin1String(theme.id))
            return QString::fromLatin1(theme.resource);
    }
    return {};
}

bool isBuiltinId(const QString &id)
{
    return !builtinResource(id).isEmpty();
}

// A theme document is ~140 KB. These caps leave headroom and stop a zip
// entry from expanding without a bound the importer agreed to.
constexpr qint64 kMaxThemeFileBytes = 2 * 1024 * 1024;
constexpr qint64 kMaxThemeTotalBytes = 8 * 1024 * 1024;
constexpr int kMaxZipEntries = 64;

constexpr int kThemeSchemaVersion = ThemeManager::kSchemaVersion;

const QStringList kGroups = {
    QStringLiteral("palette"),
    QStringLiteral("semantic"),
    QStringLiteral("components"),
    QStringLiteral("metrics"),
    QStringLiteral("typography"),
    QStringLiteral("motion"),
    QStringLiteral("window"),
};

// Palette keys a starter export keeps: surfaces, text, accents and status colors,
// which drive most of the UI. Clip, curve and gizmo colors fall through to the base.
const QStringList kStarterPaletteKeys = {
    QStringLiteral("appBackground"),
    QStringLiteral("panelBackground"),
    QStringLiteral("panelBorder"),
    QStringLiteral("panelForeground"),
    QStringLiteral("panelAccent"),
    QStringLiteral("panelAccentForeground"),
    QStringLiteral("panelMuted"),
    QStringLiteral("panelSecondaryBg"),
    QStringLiteral("panelSecondaryBorder"),
    QStringLiteral("panelSecondaryForeground"),
    QStringLiteral("border"),
    QStringLiteral("foreground"),
    QStringLiteral("mutedForeground"),
    QStringLiteral("primary"),
    QStringLiteral("primaryForeground"),
    QStringLiteral("accent"),
    QStringLiteral("accentForeground"),
    QStringLiteral("accentOnPanel"),
    QStringLiteral("popoverHover"),
    QStringLiteral("constructive"),
    QStringLiteral("destructive"),
    QStringLiteral("warning"),
    QStringLiteral("overlay"),
    QStringLiteral("scrim"),
    QStringLiteral("scrimStrong"),
    QStringLiteral("skeleton"),
    QStringLiteral("skeletonHighlight"),
    QStringLiteral("scrollbarTrack"),
    QStringLiteral("scrollbarHandle"),
    QStringLiteral("scrollbarHandleHover"),
    QStringLiteral("scrollbarHandlePressed"),
    QStringLiteral("sliderTrack"),
    QStringLiteral("sheetHandle"),
    QStringLiteral("snapGuide"),
    QStringLiteral("exportGradientTop"),
    QStringLiteral("exportGradientBottom"),
    QStringLiteral("exportGlow"),
    QStringLiteral("previewLetterbox"),
};

// A reference chain longer than this is treated as a cycle even if the detector
// missed it. Themes are a few dozen tokens deep at most.
constexpr int kMaxReferenceDepth = 64;

QString userThemesDirectory()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
           + QStringLiteral("/themes");
}

// A content:// document id has no suffix, and importLocal chooses json vs zip
// from the file name. Keep the provider's display name, and sniff when it has
// neither extension.
QString stagedThemeFileName(const QUrl &url, const QByteArray &data)
{
    QString name = AndroidUri::displayName(url);
    name.replace(QLatin1Char('/'), QLatin1Char('_'));
    name.replace(QLatin1Char('\\'), QLatin1Char('_'));
    name.replace(QLatin1Char(':'), QLatin1Char('_'));
    if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String(".."))
        name = QStringLiteral("theme");
    const QString suffix = QFileInfo(name).suffix().toLower();
    if (suffix != QLatin1String("json") && suffix != QLatin1String("zip")) {
        if (drift::zip::looksLikeZip(data.left(4)))
            name += QStringLiteral(".zip");
        else
            name += QStringLiteral(".json");
    }
    return name;
}

bool isBuiltinPath(const QString &path)
{
    for (const BuiltinTheme &theme : kBuiltinThemes) {
        if (path == QLatin1String(theme.resource))
            return true;
    }
    return false;
}

QString fallbackName(const QString &path)
{
    const QFileInfo info(path);
    if (info.fileName() == QLatin1String("theme.json"))
        return QFileInfo(info.path()).fileName();
    return info.completeBaseName();
}

QQmlPropertyMap *makeMap(QObject *parent)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 11, 0)
    QQmlPropertyMap *map = QQmlPropertyMap::create(parent);
#else
    QQmlPropertyMap *map = new QQmlPropertyMap(parent);
#endif
    // The engine must not delete maps ThemeManager still owns. Bindings hold
    // the nested objects for the life of the theme manager.
    QQmlEngine::setObjectOwnership(map, QQmlEngine::CppOwnership);
    return map;
}

QQmlPropertyMap *asMap(const QVariant &value)
{
    if (auto *map = value.value<QQmlPropertyMap *>())
        return map;
    return qobject_cast<QQmlPropertyMap *>(value.value<QObject *>());
}

bool lookup(const QVariantMap &root, const QString &dotted, QVariant *out)
{
    const QStringList parts = dotted.split(QLatin1Char('.'), Qt::SkipEmptyParts);
    if (parts.isEmpty())
        return false;
    QVariant current = root;
    for (const QString &part : parts) {
        if (current.typeId() != QMetaType::QVariantMap)
            return false;
        const QVariantMap map = current.toMap();
        if (!map.contains(part))
            return false;
        current = map.value(part);
    }
    *out = current;
    return true;
}

QVariant lookupPath(const QVariantMap &root, const QString &dotted)
{
    QVariant value;
    if (!lookup(root, dotted, &value))
        return {};
    return value;
}

bool isColorLiteral(const QString &text)
{
    static const QRegularExpression re(
        QStringLiteral("^#(?:[0-9A-Fa-f]{3}|[0-9A-Fa-f]{4}|[0-9A-Fa-f]{6}|[0-9A-Fa-f]{8})$"));
    return re.match(text).hasMatch();
}

bool isReference(const QString &text)
{
    static const QRegularExpression re(
        QStringLiteral("^\\$[A-Za-z_][A-Za-z0-9_]*(?:\\.[A-Za-z_][A-Za-z0-9_]*)*$"));
    return re.match(text).hasMatch();
}

bool isValidSlotName(const QString &slot)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*$"));
    return re.match(slot).hasMatch();
}

[[nodiscard]] Expected<QVariantMap> readObject(const QString &path, bool warn = true)
{
    // Compiled-in qrc themes never change at runtime; caching their parsed maps avoids re-parsing
    // thousands of tokens on every ThemeManager construction, theme switch, and user-theme extends.
    const bool builtinQrc = path.startsWith(QLatin1String(":/"));
    if (builtinQrc) {
        static std::mutex cacheMutex;
        static QHash<QString, QVariantMap> cache;
        {
            std::lock_guard<std::mutex> lock(cacheMutex);
            const auto it = cache.constFind(path);
            if (it != cache.cend())
                return it.value();
        }
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            const QString message = QStringLiteral("cannot open %1: %2").arg(path, file.errorString());
            if (warn)
                qWarning("theme: %s", qPrintable(message));
            return std::unexpected(message);
        }
        auto parsed = drift::json::readTolerant<QVariantMap>(file.readAll());
        if (!parsed) {
            const QString message = QStringLiteral("invalid JSON in %1: %2").arg(path, parsed.error());
            if (warn)
                qWarning("theme: %s", qPrintable(message));
            return std::unexpected(message);
        }
        std::lock_guard<std::mutex> lock(cacheMutex);
        cache.insert(path, *parsed);
        return *parsed;
    }

    QFile file(path);
    if (file.exists() && file.size() > kMaxThemeFileBytes) {
        const QString message = QStringLiteral("theme file is larger than %1 bytes: %2")
                                    .arg(kMaxThemeFileBytes)
                                    .arg(path);
        if (warn)
            qWarning("theme: %s", qPrintable(message));
        return std::unexpected(message);
    }
    if (!file.open(QIODevice::ReadOnly)) {
        const QString message = QStringLiteral("cannot open %1: %2").arg(path, file.errorString());
        if (warn)
            qWarning("theme: %s", qPrintable(message));
        return std::unexpected(message);
    }
    auto parsed = drift::json::readTolerant<QVariantMap>(file.readAll());
    if (!parsed) {
        const QString message = QStringLiteral("invalid JSON in %1: %2").arg(path, parsed.error());
        if (warn)
            qWarning("theme: %s", qPrintable(message));
        return std::unexpected(message);
    }
    return *parsed;
}

QString readThemeName(const QString &path)
{
    // Name lookup walks every file in the themes directory. The caller reports
    // a real load failure; scanning must not warn about files it only peeks at.
    const auto doc = readObject(path, false);
    if (!doc)
        return {};
    const QVariant name = doc->value(QStringLiteral("name"));
    if (name.typeId() != QMetaType::QString)
        return {};
    return name.toString().trimmed();
}

[[nodiscard]] Expected<> validateOverlay(const QVariantMap &overlay, const QString &path)
{
    auto fail = [&](const QString &message) {
        qWarning("theme: %s (%s)", qPrintable(message), qPrintable(path));
        return std::unexpected(message);
    };
    for (auto it = overlay.cbegin(); it != overlay.cend(); ++it) {
        if (it.key() == QLatin1String("name") || it.key() == QLatin1String("extends")
            || it.key() == QLatin1String("variant") || it.key() == QLatin1String("variants"))
            return fail(QStringLiteral("a variant overlay cannot contain \"%1\"").arg(it.key()));
        if (!kGroups.contains(it.key())) {
            qWarning("theme: unknown key \"%s\" in %s", qPrintable(it.key()), qPrintable(path));
            continue;
        }
        if (it.value().typeId() != QMetaType::QVariantMap)
            return fail(QStringLiteral("\"%1\" must be an object").arg(it.key()));
    }
    if (overlay.contains(QStringLiteral("window"))) {
        const QVariantMap window = overlay.value(QStringLiteral("window")).toMap();
        if (window.contains(QStringLiteral("translucent"))
            && window.value(QStringLiteral("translucent")).typeId() != QMetaType::Bool)
            return fail(QStringLiteral("window.translucent must be a boolean"));
        if (window.contains(QStringLiteral("backdrop"))
            && window.value(QStringLiteral("backdrop")).typeId() != QMetaType::QString)
            return fail(QStringLiteral("window.backdrop must be a string"));
    }
    return {};
}

[[nodiscard]] Expected<> validateStructure(const QVariantMap &doc, const QString &path)
{
    auto fail = [&](const QString &message) {
        qWarning("theme: %s (%s)", qPrintable(message), qPrintable(path));
        return std::unexpected(message);
    };

    const auto requireString = [&](const char *key, bool allowMissing) -> Expected<> {
        if (!doc.contains(QLatin1String(key)))
            return allowMissing ? Expected<>() : std::unexpected(QString());
        if (doc.value(QLatin1String(key)).typeId() != QMetaType::QString
            || doc.value(QLatin1String(key)).toString().trimmed().isEmpty())
            return fail(QStringLiteral("\"%1\" must be a non-empty string").arg(QLatin1String(key)));
        return {};
    };
    if (const auto named = requireString("name", true); !named)
        return named;
    if (const auto extends = requireString("extends", true); !extends)
        return extends;
    if (doc.contains(QStringLiteral("schemaVersion"))) {
        const QVariant version = doc.value(QStringLiteral("schemaVersion"));
        const int versionType = version.typeId();
        if ((versionType != QMetaType::Double && versionType != QMetaType::Int
             && versionType != QMetaType::LongLong)
            || version.toDouble() < 1 || version.toDouble() != std::floor(version.toDouble()))
            return fail(QStringLiteral("\"schemaVersion\" must be a positive integer"));
    }
    if (doc.contains(QStringLiteral("variant"))) {
        const QString variant = doc.value(QStringLiteral("variant")).toString();
        if (variant != QLatin1String("dark") && variant != QLatin1String("light"))
            return fail(QStringLiteral("\"variant\" must be \"dark\" or \"light\""));
    }

    for (auto it = doc.cbegin(); it != doc.cend(); ++it) {
        if (it.key() == QLatin1String("name") || it.key() == QLatin1String("variant")
            || it.key() == QLatin1String("extends") || it.key() == QLatin1String("variants")
            || it.key() == QLatin1String("schemaVersion") || kGroups.contains(it.key()))
            continue;
        qWarning("theme: unknown key \"%s\" in %s", qPrintable(it.key()), qPrintable(path));
    }

    if (doc.contains(QStringLiteral("variants"))) {
        if (doc.value(QStringLiteral("variants")).typeId() != QMetaType::QVariantMap)
            return fail(QStringLiteral("\"variants\" must be an object"));
        const QVariantMap variants = doc.value(QStringLiteral("variants")).toMap();
        for (auto it = variants.cbegin(); it != variants.cend(); ++it) {
            if (it.key() != QLatin1String("dark") && it.key() != QLatin1String("light"))
                return fail(QStringLiteral("variants.%1 is not \"dark\" or \"light\"").arg(it.key()));
            if (it.value().typeId() != QMetaType::QVariantMap)
                return fail(QStringLiteral("variants.%1 must be an object").arg(it.key()));
            if (const auto overlay = validateOverlay(it.value().toMap(), path + QStringLiteral("#variants.") + it.key());
                !overlay)
                return fail(overlay.error());
        }
    }

    for (const QString &group : kGroups) {
        if (!doc.contains(group))
            continue;
        if (doc.value(group).typeId() != QMetaType::QVariantMap)
            return fail(QStringLiteral("\"%1\" must be an object").arg(group));
    }

    if (doc.contains(QStringLiteral("palette"))) {
        const QVariantMap palette = doc.value(QStringLiteral("palette")).toMap();
        for (auto it = palette.cbegin(); it != palette.cend(); ++it) {
            if (it.value().typeId() != QMetaType::QString)
                return fail(QStringLiteral("palette.%1 must be a string").arg(it.key()));
        }
    }

    if (doc.contains(QStringLiteral("window"))) {
        const QVariantMap window = doc.value(QStringLiteral("window")).toMap();
        if (window.contains(QStringLiteral("translucent"))
            && window.value(QStringLiteral("translucent")).typeId() != QMetaType::Bool)
            return fail(QStringLiteral("window.translucent must be a boolean"));
        if (window.contains(QStringLiteral("backdrop"))
            && window.value(QStringLiteral("backdrop")).typeId() != QMetaType::QString)
            return fail(QStringLiteral("window.backdrop must be a string"));
        if (window.contains(QStringLiteral("backgroundOpacity"))) {
            const QVariant opacity = window.value(QStringLiteral("backgroundOpacity"));
            const int opacityType = opacity.typeId();
            if (opacityType != QMetaType::Double && opacityType != QMetaType::Int
                && opacityType != QMetaType::LongLong)
                return fail(QStringLiteral("window.backgroundOpacity must be a number"));
            const double value = opacity.toDouble();
            if (value < 0.0 || value > 1.0)
                qWarning("theme: window.backgroundOpacity %g is outside 0..1 in %s", value,
                         qPrintable(path));
        }
    }
    return {};
}

QVariant deepMerge(const QVariant &base, const QVariant &overlay)
{
    if (base.typeId() == QMetaType::QVariantMap && overlay.typeId() == QMetaType::QVariantMap) {
        QVariantMap result = base.toMap();
        const QVariantMap over = overlay.toMap();
        for (auto it = over.cbegin(); it != over.cend(); ++it)
            result.insert(it.key(), deepMerge(result.value(it.key()), it.value()));
        return result;
    }
    return overlay;
}

QVariant resolveTree(const QVariant &value, const QVariantMap &root, QStringList *stack,
                     const QString &path, const QString &filePath)
{
    if (value.typeId() == QMetaType::QString) {
        const QString text = value.toString().trimmed();
        if (!text.startsWith(QLatin1Char('$')))
            return text;
        if (!isReference(text)) {
            qWarning("theme: malformed reference \"%s\" at %s in %s", qPrintable(text),
                     qPrintable(path), qPrintable(filePath));
            return text;
        }
        const QString ref = text.mid(1);
        if (stack->contains(ref) || stack->size() >= kMaxReferenceDepth) {
            qWarning("theme: reference cycle at %s involving $%s in %s", qPrintable(path),
                     qPrintable(ref), qPrintable(filePath));
            return text;
        }
        QVariant target;
        if (!lookup(root, ref, &target)) {
            qWarning("theme: unresolved reference $%s at %s in %s", qPrintable(ref),
                     qPrintable(path), qPrintable(filePath));
            return text;
        }
        stack->append(ref);
        const QVariant resolved = resolveTree(target, root, stack, ref, filePath);
        stack->removeLast();
        return resolved;
    }
    if (value.typeId() == QMetaType::QVariantMap) {
        QVariantMap result;
        const QVariantMap map = value.toMap();
        for (auto it = map.cbegin(); it != map.cend(); ++it) {
            const QString childPath = path.isEmpty() ? it.key() : path + QLatin1Char('.') + it.key();
            result.insert(it.key(), resolveTree(it.value(), root, stack, childPath, filePath));
        }
        return result;
    }
    if (value.typeId() == QMetaType::QVariantList) {
        QVariantList result;
        const QVariantList list = value.toList();
        for (int i = 0; i < list.size(); ++i) {
            const QString childPath = path + QLatin1Char('[') + QString::number(i) + QLatin1Char(']');
            result.append(resolveTree(list.at(i), root, stack, childPath, filePath));
        }
        return result;
    }
    return value;
}

QVariant coerceTree(const QVariant &value, const QString &path, const QString &filePath)
{
    if (value.typeId() == QMetaType::QString) {
        const QString text = value.toString();
        if (!text.startsWith(QLatin1Char('#')))
            return text;
        if (!isColorLiteral(text)) {
            qWarning("theme: invalid color \"%s\" at %s in %s", qPrintable(text), qPrintable(path),
                     qPrintable(filePath));
            return text;
        }
        const QColor color(text);
        if (!color.isValid()) {
            qWarning("theme: invalid color \"%s\" at %s in %s", qPrintable(text), qPrintable(path),
                     qPrintable(filePath));
            return text;
        }
        return color;
    }
    if (value.typeId() == QMetaType::QVariantMap) {
        QVariantMap result;
        const QVariantMap map = value.toMap();
        for (auto it = map.cbegin(); it != map.cend(); ++it) {
            const QString childPath = path.isEmpty() ? it.key() : path + QLatin1Char('.') + it.key();
            result.insert(it.key(), coerceTree(it.value(), childPath, filePath));
        }
        return result;
    }
    if (value.typeId() == QMetaType::QVariantList) {
        QVariantList result;
        const QVariantList list = value.toList();
        for (int i = 0; i < list.size(); ++i) {
            const QString childPath = path + QLatin1Char('[') + QString::number(i) + QLatin1Char(']');
            result.append(coerceTree(list.at(i), childPath, filePath));
        }
        return result;
    }
    return value;
}

void removeKey(QQmlPropertyMap *map, const QString &key)
{
    QQmlPropertyMap *child = asMap(map->value(key));
    map->clear(key);
    if (child)
        child->deleteLater();
}

void syncMap(QQmlPropertyMap *map, const QVariantMap &data)
{
    const QStringList existing = map->keys();
    for (const QString &key : existing) {
        if (!data.contains(key))
            removeKey(map, key);
    }
    // One insert for the lot: each single-key insert of a new key extends the map's metaobject,
    // which made filling a theme's few thousand tokens quadratic.
    QVariantHash changed;
    for (auto it = data.cbegin(); it != data.cend(); ++it) {
        if (it.value().typeId() == QMetaType::QVariantMap) {
            QQmlPropertyMap *child = asMap(map->value(it.key()));
            if (!child) {
                child = makeMap(map);
                changed.insert(it.key(), QVariant::fromValue(static_cast<QObject *>(child)));
            }
            syncMap(child, it.value().toMap());
            continue;
        }
        if (QQmlPropertyMap *old = asMap(map->value(it.key()))) {
            map->clear(it.key());
            old->deleteLater();
        }
        if (map->value(it.key()) != it.value())
            changed.insert(it.key(), it.value());
    }
    if (!changed.isEmpty())
        map->insert(changed);
}

void stripOverlayMeta(QVariantMap *overlay)
{
    overlay->remove(QStringLiteral("name"));
    overlay->remove(QStringLiteral("extends"));
    overlay->remove(QStringLiteral("variant"));
    overlay->remove(QStringLiteral("variants"));
}

bool isSafeThemeId(const QString &name)
{
    if (name.isEmpty() || isBuiltinId(name) || name == QLatin1String("system"))
        return false;
    if (name.startsWith(QLatin1Char('.')))
        return false;
    if (name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\'))
        || name.contains(QLatin1String("..")))
        return false;
    for (const QChar ch : name) {
        if (ch.unicode() < 32)
            return false;
    }
    return true;
}

bool pathIsInside(const QString &root, const QString &candidate)
{
    const QString rootPath = QFileInfo(root).absoluteFilePath();
    const QString candidatePath = QFileInfo(candidate).absoluteFilePath();
    return candidatePath == rootPath
           || candidatePath.startsWith(rootPath + QLatin1Char('/'));
}

QString colorToHex(const QColor &color)
{
    if (!color.isValid())
        return {};
    if (color.alpha() == 255)
        return color.name(QColor::HexRgb);
    return color.name(QColor::HexArgb);
}

QVariant withColorsAsHex(const QVariant &value)
{
    if (value.typeId() == QMetaType::QColor)
        return colorToHex(value.value<QColor>());
    if (value.typeId() == QMetaType::QVariantMap) {
        QVariantMap map = value.toMap();
        for (auto it = map.begin(); it != map.end(); ++it)
            it.value() = withColorsAsHex(it.value());
        return map;
    }
    if (value.typeId() == QMetaType::QVariantList) {
        QVariantList list = value.toList();
        for (QVariant &entry : list)
            entry = withColorsAsHex(entry);
        return list;
    }
    return value;
}

QByteArray themeFileBytes(const QVariantMap &doc)
{
    return drift::json::write(withColorsAsHex(doc), true) + '\n';
}

bool isJunkZipPath(const QString &path)
{
    if (path.startsWith(QLatin1String("__MACOSX/")))
        return true;
    const QString base = path.section(QLatin1Char('/'), -1);
    return base == QLatin1String(".DS_Store") || base.startsWith(QLatin1String("._"));
}

bool isAllowedThemeRelative(const QString &relative)
{
    if (relative == QLatin1String("theme.json") || relative == QLatin1String("theme.dark.json")
        || relative == QLatin1String("theme.light.json"))
        return true;
    if (!relative.startsWith(QLatin1String("qml/")))
        return false;
    const QString base = relative.mid(4);
    if (base.isEmpty() || base.contains(QLatin1Char('/')))
        return false;
    if (!base.endsWith(QLatin1String(".qml")))
        return false;
    return isValidSlotName(base.chopped(4));
}

// Walks the central directory itself so a traversal entry that ZipArchive
// would drop still fails the import, and so unix symlink entries are rejected
// before any byte is written.
[[nodiscard]] Expected<> zipIsSafe(QFile &file)
{
    auto fail = [](const QString &message) { return std::unexpected(message); };
    if (file.size() > kMaxThemeTotalBytes)
        return fail(QStringLiteral("theme archive is too large"));

    const qint64 fileSize = file.size();
    if (fileSize < 22)
        return fail(QStringLiteral("not a valid ZIP archive"));
    const qint64 scanLen = qMin(fileSize, static_cast<qint64>(65535 + 22));
    if (!file.seek(fileSize - scanLen))
        return fail(QStringLiteral("not a valid ZIP archive"));
    const QByteArray tail = file.read(scanLen);
    int eocd = -1;
    for (int i = tail.size() - 22; i >= 0; --i) {
        if (static_cast<uchar>(tail.at(i)) == 0x50 && static_cast<uchar>(tail.at(i + 1)) == 0x4b
            && static_cast<uchar>(tail.at(i + 2)) == 0x05 && static_cast<uchar>(tail.at(i + 3)) == 0x06) {
            eocd = i;
            break;
        }
    }
    if (eocd < 0 || eocd + 22 > tail.size())
        return fail(QStringLiteral("not a valid ZIP archive"));

    const auto readU16 = [](const char *p) {
        const auto *b = reinterpret_cast<const uchar *>(p);
        return static_cast<quint16>(b[0] | (b[1] << 8));
    };
    const auto readU32 = [](const char *p) {
        const auto *b = reinterpret_cast<const uchar *>(p);
        return static_cast<quint32>(b[0] | (b[1] << 8) | (b[2] << 16) | (b[3] << 24));
    };

    const char *eocdPtr = tail.constData() + eocd;
    const quint16 totalEntries = readU16(eocdPtr + 10);
    const quint32 cdOffset = readU32(eocdPtr + 16);
    if (totalEntries > kMaxZipEntries)
        return fail(QStringLiteral("theme archive has too many entries"));
    if (!file.seek(cdOffset))
        return fail(QStringLiteral("not a valid ZIP archive"));

    qint64 uncompressedTotal = 0;
    for (int i = 0; i < totalEntries; ++i) {
        const QByteArray header = file.read(46);
        if (header.size() < 46 || readU32(header.constData()) != 0x02014b50)
            return fail(QStringLiteral("not a valid ZIP archive"));
        const quint16 method = readU16(header.constData() + 10);
        const quint32 compressed = readU32(header.constData() + 20);
        const quint32 uncompressed = readU32(header.constData() + 24);
        const quint16 nameLen = readU16(header.constData() + 28);
        const quint16 extraLen = readU16(header.constData() + 30);
        const quint16 commentLen = readU16(header.constData() + 32);
        const quint16 madeBy = readU16(header.constData() + 4);
        const quint32 externalAttrs = readU32(header.constData() + 38);
        const QByteArray nameBytes = file.read(nameLen);
        if (nameBytes.size() != nameLen)
            return fail(QStringLiteral("not a valid ZIP archive"));
        if (extraLen + commentLen > 0 && !file.seek(file.pos() + extraLen + commentLen))
            return fail(QStringLiteral("not a valid ZIP archive"));

        const QString name = QString::fromUtf8(nameBytes);
        if (name.isEmpty())
            return fail(QStringLiteral("theme archive contains an empty path"));
        const bool directory = name.endsWith(QLatin1Char('/')) || name.endsWith(QLatin1Char('\\'));
        if (name.startsWith(QLatin1Char('/')) || name.startsWith(QLatin1Char('\\'))
            || name.contains(QLatin1String("..")) || name.contains(QLatin1Char(':'))
            || name.contains(QLatin1Char('\\')))
            return fail(QStringLiteral("theme archive path is not allowed: %1").arg(name));
        if ((madeBy >> 8) == 3) {
            const quint32 mode = externalAttrs >> 16;
            if ((mode & 0170000) == 0120000)
                return fail(QStringLiteral("theme archive contains a symlink: %1").arg(name));
        }
        if (directory || isJunkZipPath(name))
            continue;
        if (method != 0 && method != 8)
            return fail(QStringLiteral("theme archive entry uses an unsupported method: %1").arg(name));
        if (compressed > kMaxThemeFileBytes || uncompressed > kMaxThemeFileBytes)
            return fail(QStringLiteral("theme archive entry is too large: %1").arg(name));
        uncompressedTotal += uncompressed;
        if (uncompressedTotal > kMaxThemeTotalBytes)
            return fail(QStringLiteral("theme archive is too large"));
    }
    return {};
}

} // namespace

ThemeManager *ThemeManager::shared()
{
    static ThemeManager instance;
    return &instance;
}

QVariantMap ThemeManager::builtinComponent(const QString &variant, const QString &component)
{
    const QString path = QString::fromLatin1(variant == QLatin1String("light") ? kLightResource : kDarkResource);
    const auto parsed = readObject(path);
    if (!parsed)
        return {};
    const QVariantMap &root = *parsed;
    const QString at = QStringLiteral("components.") + component;
    QStringList stack;
    const QVariant resolved = resolveTree(lookupPath(root, at), root, &stack, at, path);
    return coerceTree(resolved, at, path).toMap();
}

ThemeManager *ThemeManager::create(QQmlEngine *, QJSEngine *)
{
    // shared() is a function-local static, so the engine must never delete it.
    QJSEngine::setObjectOwnership(shared(), QJSEngine::CppOwnership);
    return shared();
}

ThemeManager::ThemeManager(QObject *parent)
    : QObject(parent)
    , m_palette(makeMap(this))
    , m_semantic(makeMap(this))
    , m_components(makeMap(this))
    , m_metrics(makeMap(this))
    , m_typography(makeMap(this))
    , m_motion(makeMap(this))
    , m_window(makeMap(this))
    , m_tokens(new ThemeTokens({{QStringLiteral("components"), m_components},
                                {QStringLiteral("semantic"), m_semantic},
                                {QStringLiteral("metrics"), m_metrics},
                                {QStringLiteral("typography"), m_typography},
                                {QStringLiteral("motion"), m_motion},
                                {QStringLiteral("window"), m_window}},
                               this))
    , m_watcher(this)
{
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &ThemeManager::onThemeFileChanged);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &ThemeManager::onThemeFileChanged);

    {
        QSettings settings;
        settings.beginGroup(QStringLiteral("Theme"));
        m_hotReload = settings.value(QStringLiteral("hotReload"), false).toBool();
        const QColor accent(settings.value(QStringLiteral("accent")).toString());
        if (accent.isValid())
            m_accentOverride = accent.name();
    }

    if (auto dark = readTheme(QStringLiteral("dark")))
        m_builtinDark = dark->document;
    else
        qWarning("theme: %s", qPrintable(dark.error()));
    if (auto light = readTheme(QStringLiteral("light")))
        m_builtinLight = light->document;
    else
        qWarning("theme: %s", qPrintable(light.error()));

    if (!m_builtinDark.isEmpty()) {
        Loaded dark;
        dark.name = m_builtinDark.value(QStringLiteral("name")).toString();
        if (dark.name.isEmpty())
            dark.name = QStringLiteral("dark");
        dark.path = QString::fromLatin1(kDarkResource);
        dark.variant = QStringLiteral("dark");
        dark.user = false;
        dark.document = m_builtinDark;
        apply(dark);
    }
    restorePersisted();
}

QStringList ThemeManager::availableThemes() const
{
    QStringList names;
    for (const BuiltinTheme &theme : kBuiltinThemes)
        names.append(QString::fromLatin1(theme.id));
    QStringList user;
    const QDir dir(userThemesDirectory());
    if (!dir.exists())
        return names;

    const QFileInfoList entries = dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &info : entries) {
        QString path;
        if (info.isDir()) {
            path = info.filePath() + QStringLiteral("/theme.json");
            if (!QFile::exists(path))
                continue;
        } else if (info.suffix().compare(QLatin1String("json"), Qt::CaseInsensitive) == 0) {
            path = info.absoluteFilePath();
        } else {
            continue;
        }

        QString name = readThemeName(path);
        if (name.isEmpty())
            name = info.isDir() ? info.fileName() : info.completeBaseName();
        if (isBuiltinId(name)) {
            qWarning("theme: user theme \"%s\" collides with a built-in (%s)", qPrintable(name),
                     qPrintable(path));
            continue;
        }
        if (names.contains(name) || user.contains(name)) {
            qWarning("theme: duplicate theme name \"%s\" (%s)", qPrintable(name), qPrintable(path));
            continue;
        }
        user.append(name);
    }
    user.sort();
    names.append(user);
    return names;
}

QVariant ThemeManager::token(const QString &dottedPath) const
{
    return lookupPath(m_resolved, dottedPath);
}

QVariant ThemeManager::builtinToken(const QString &variant, const QString &dottedPath) const
{
    if (variant == QLatin1String("dark"))
        return lookupPath(m_builtinDark, dottedPath);
    if (variant == QLatin1String("light"))
        return lookupPath(m_builtinLight, dottedPath);
    qWarning("theme: unknown variant \"%s\"", qPrintable(variant));
    return {};
}

bool ThemeManager::loadTheme(const QString &nameOrPath)
{
    const auto loaded = readTheme(nameOrPath);
    if (!loaded) {
        setLastError(loaded.error().isEmpty() ? QStringLiteral("cannot load theme") : loaded.error());
        qWarning("theme: cannot load \"%s\": %s", qPrintable(nameOrPath), qPrintable(m_lastError));
        return false;
    }
    apply(*loaded);
    setLastError({});
    return true;
}

void ThemeManager::reload()
{
    if (m_sourcePath.isEmpty()) {
        loadTheme(m_requestedVariant.isEmpty() ? QStringLiteral("dark") : m_requestedVariant);
        return;
    }
    const auto loaded = readTheme(m_sourcePath);
    if (!loaded) {
        qWarning("theme: reload failed for %s: %s", qPrintable(m_sourcePath), qPrintable(loaded.error()));
        const QString fallback = m_requestedVariant == QLatin1String("light") ? QStringLiteral("light")
                                                                               : QStringLiteral("dark");
        const QString fallbackPath = fallback == QLatin1String("light") ? QString::fromLatin1(kLightResource)
                                                                        : QString::fromLatin1(kDarkResource);
        if (m_sourcePath != fallbackPath)
            loadTheme(fallback);
        return;
    }
    apply(*loaded);
}

void ThemeManager::setVariant(const QString &variant)
{
    if (variant != QLatin1String("dark") && variant != QLatin1String("light")) {
        qWarning("theme: unknown variant \"%s\"", qPrintable(variant));
        return;
    }
    if (m_requestedVariant == variant && m_userTheme && !m_hasVariants)
        return;
    if (m_requestedVariant == variant && !m_userTheme && m_currentTheme == variant)
        return;
    m_requestedVariant = variant;
    if (m_userTheme) {
        if (!m_hasVariants)
            return;
        const auto loaded = readTheme(m_sourcePath);
        if (!loaded) {
            qWarning("theme: cannot apply variant \"%s\": %s", qPrintable(variant), qPrintable(loaded.error()));
            return;
        }
        apply(*loaded);
        return;
    }
    // A pinned built-in stays until select() changes it. Theme.qml still calls
    // setVariant on every darkMode change, including while that pin is set.
    if (isBuiltinId(m_selection))
        return;
    // Session override (DRIFT_THEME). Theme.qml calls setVariant at startup and
    // on every darkMode change; that must not swap the override for a built-in.
    // Dual-variant overrides already swapped their overlay above.
    if (m_sessionOverride)
        return;
    if (m_currentTheme != variant)
        loadTheme(variant);
}

bool ThemeManager::applySessionOverride(const QString &nameOrPath)
{
    const QString theme = nameOrPath.trimmed();
    if (theme.isEmpty()) {
        setLastError(QStringLiteral("empty theme override"));
        return false;
    }
    if (!loadTheme(theme))
        return false;
    m_sessionOverride = true;
    return true;
}

bool ThemeManager::applyEnvironmentOverride()
{
    const QString themeOverride = qEnvironmentVariable("DRIFT_THEME");
    if (themeOverride.isEmpty())
        return false;
    return applySessionOverride(themeOverride);
}

QUrl ThemeManager::overrideUrl(const QString &slot) const
{
    if (!isValidSlotName(slot) || !m_userTheme || !isFolderTheme(m_sourcePath))
        return {};
    if (!isThemeTrusted(m_currentTheme))
        return {};
    const QString qmlFile = QDir(themeQmlDirectory(m_sourcePath)).filePath(slot + QStringLiteral(".qml"));
    if (!QFileInfo::exists(qmlFile))
        return {};
    return QUrl::fromLocalFile(QFileInfo(qmlFile).absoluteFilePath());
}

bool ThemeManager::isThemeTrusted(const QString &name) const
{
    const QString theme = name.trimmed();
    if (theme.isEmpty())
        return false;
    return readTrustedThemes().contains(theme);
}

void ThemeManager::setThemeTrusted(const QString &name, bool trusted)
{
    const QString theme = name.trimmed();
    if (theme.isEmpty())
        return;
    QStringList names = readTrustedThemes();
    const bool listed = names.contains(theme);
    if (trusted == listed)
        return;
    if (trusted)
        names.append(theme);
    else
        names.removeAll(theme);
    writeTrustedThemes(names);
    emit availableThemesChanged();
    if (theme == m_currentTheme)
        emit themeChanged();
}

QStringList ThemeManager::overrideSlots(const QString &name) const
{
    const QString path = pathForThemeName(name.trimmed()).value_or(QString());
    if (path.isEmpty() || !isFolderTheme(path))
        return {};
    const QDir dir(themeQmlDirectory(path));
    if (!dir.exists())
        return {};
    const QStringList files = dir.entryList({QStringLiteral("*.qml")}, QDir::Files, QDir::Name);
    // `slots` is a Qt macro, so the list cannot use that name.
    QStringList slotNames;
    slotNames.reserve(files.size());
    for (const QString &file : files) {
        const QString base = QFileInfo(file).completeBaseName();
        if (isValidSlotName(base))
            slotNames.append(base);
    }
    return slotNames;
}

QString ThemeManager::themeQmlDirectory(const QString &themeJsonPath) const
{
    const QFileInfo info(themeJsonPath);
    if (info.fileName() != QLatin1String("theme.json") || themeJsonPath.startsWith(QLatin1Char(':')))
        return {};
    return info.dir().absoluteFilePath(QStringLiteral("qml"));
}

bool ThemeManager::isFolderTheme(const QString &themeJsonPath) const
{
    return !themeQmlDirectory(themeJsonPath).isEmpty();
}

bool ThemeManager::isThemeWatchPath(const QString &path) const
{
    const QString absolute = QFileInfo(path).absoluteFilePath();
    if (absolute == QFileInfo(m_sourcePath).absoluteFilePath())
        return true;
    const QFileInfo source(m_sourcePath);
    if (source.fileName() != QLatin1String("theme.json") || m_sourcePath.startsWith(QLatin1Char(':')))
        return false;
    const QString themeDir = source.dir().absolutePath();
    if (absolute == themeDir)
        return true;
    const QString darkSide = QFileInfo(source.dir().filePath(QStringLiteral("theme.dark.json"))).absoluteFilePath();
    const QString lightSide = QFileInfo(source.dir().filePath(QStringLiteral("theme.light.json"))).absoluteFilePath();
    if (absolute == darkSide || absolute == lightSide)
        return true;
    const QString qmlDir = themeQmlDirectory(m_sourcePath);
    return absolute == qmlDir || absolute.startsWith(qmlDir + QLatin1Char('/'));
}

QStringList ThemeManager::readTrustedThemes() const
{
    QSettings settings;
    settings.beginGroup(QStringLiteral("Theme"));
    return settings.value(QStringLiteral("trusted")).toStringList();
}

void ThemeManager::writeTrustedThemes(const QStringList &names)
{
    QSettings settings;
    settings.beginGroup(QStringLiteral("Theme"));
    settings.setValue(QStringLiteral("trusted"), names);
}

void ThemeManager::setHotReload(bool enabled)
{
    if (m_hotReload == enabled)
        return;
    m_hotReload = enabled;
    QSettings settings;
    settings.beginGroup(QStringLiteral("Theme"));
    settings.setValue(QStringLiteral("hotReload"), m_hotReload);
    updateWatch();
    emit hotReloadChanged();
}

void ThemeManager::setAccentOverride(const QString &color)
{
    const QColor parsed(color);
    const QString normalized = parsed.isValid() ? parsed.name() : QString();
    if (normalized == m_accentOverride)
        return;
    m_accentOverride = normalized;
    QSettings settings;
    settings.beginGroup(QStringLiteral("Theme"));
    if (m_accentOverride.isEmpty())
        settings.remove(QStringLiteral("accent"));
    else
        settings.setValue(QStringLiteral("accent"), m_accentOverride);
    reload();
    emit accentOverrideChanged();
}

void ThemeManager::setLastError(const QString &error)
{
    if (m_lastError == error)
        return;
    m_lastError = error;
    emit lastErrorChanged();
}

void ThemeManager::writeSelection() const
{
    QSettings settings;
    settings.beginGroup(QStringLiteral("Theme"));
    settings.setValue(QStringLiteral("selection"), m_selection);
}

void ThemeManager::restorePersisted()
{
    QSettings settings;
    settings.beginGroup(QStringLiteral("Theme"));
    const QString saved = settings.value(QStringLiteral("selection"), QStringLiteral("system")).toString().trimmed();
    if (saved.isEmpty() || saved == QLatin1String("system")) {
        m_selection = QStringLiteral("system");
        return;
    }
    if (!select(saved)) {
        qWarning("theme: saved selection \"%s\" is unavailable (%s); using system", qPrintable(saved),
                 qPrintable(m_lastError));
        m_selection = QStringLiteral("system");
        writeSelection();
        setLastError({});
        if (m_userTheme || m_currentTheme != QLatin1String("dark"))
            loadTheme(QStringLiteral("dark"));
    }
}

Expected<QString> ThemeManager::locate(const QString &nameOrPath) const
{
    QString text = nameOrPath.trimmed();
    if (text.startsWith(QLatin1String("qrc:")))
        text.remove(0, 3);
    if (const QString builtin = builtinResource(text); !builtin.isEmpty())
        return builtin;

    const QFileInfo info(text);
    if (info.exists()) {
        if (info.isDir()) {
            const QString themeFile = info.filePath() + QStringLiteral("/theme.json");
            if (!QFile::exists(themeFile))
                return std::unexpected(QStringLiteral("no theme.json in %1").arg(info.filePath()));
            return themeFile;
        }
        return info.absoluteFilePath().startsWith(QLatin1Char(':')) ? text : info.absoluteFilePath();
    }
    if (text.startsWith(QLatin1Char(':')) || text.contains(QLatin1Char('/')) || text.contains(QLatin1Char('\\')))
        return std::unexpected(QStringLiteral("theme file not found: %1").arg(text));

    return pathForThemeName(text);
}

Expected<QString> ThemeManager::pathForThemeName(const QString &name) const
{
    if (const QString builtin = builtinResource(name); !builtin.isEmpty())
        return builtin;

    const QDir dir(userThemesDirectory());
    if (dir.exists()) {
        const QFileInfoList entries = dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo &info : entries) {
            QString path;
            QString fallback;
            if (info.isDir()) {
                path = info.filePath() + QStringLiteral("/theme.json");
                if (!QFile::exists(path))
                    continue;
                fallback = info.fileName();
            } else if (info.suffix().compare(QLatin1String("json"), Qt::CaseInsensitive) == 0) {
                path = info.absoluteFilePath();
                fallback = info.completeBaseName();
            } else {
                continue;
            }
            QString themeName = readThemeName(path);
            if (themeName.isEmpty())
                themeName = fallback;
            if (themeName == name)
                return path;
        }
    }
    return std::unexpected(QStringLiteral("unknown theme \"%1\"").arg(name));
}

Expected<QVariantMap> ThemeManager::compose(const QString &path, QStringList *stack) const
{
    if (stack->contains(path)) {
        const QString message = QStringLiteral("extends cycle at %1").arg(path);
        qWarning("theme: %s", qPrintable(message));
        return std::unexpected(message);
    }
    stack->append(path);

    const auto read = readObject(path);
    if (!read) {
        stack->removeLast();
        return std::unexpected(read.error());
    }
    QVariantMap doc = *read;
    if (const auto valid = validateStructure(doc, path); !valid) {
        stack->removeLast();
        return std::unexpected(valid.error());
    }
    if (doc.contains(QStringLiteral("extends"))) {
        const QString baseName = doc.take(QStringLiteral("extends")).toString();
        const auto basePath = pathForThemeName(baseName);
        if (!basePath) {
            qWarning("theme: %s (from %s)", qPrintable(basePath.error()), qPrintable(path));
            stack->removeLast();
            return std::unexpected(basePath.error());
        }
        const auto composed = compose(*basePath, stack);
        if (!composed) {
            stack->removeLast();
            return std::unexpected(composed.error());
        }
        const QVariantMap &base = *composed;
        // A newer base can carry keys this build does not understand either.
        const int version = std::max(base.value(QStringLiteral("schemaVersion")).toInt(),
                                     doc.value(QStringLiteral("schemaVersion")).toInt());
        doc = deepMerge(base, doc).toMap();
        if (version > 0)
            doc.insert(QStringLiteral("schemaVersion"), version);
    }
    stack->removeLast();
    return doc;
}

Expected<ThemeManager::Loaded> ThemeManager::readTheme(const QString &nameOrPath) const
{
    const auto located = locate(nameOrPath);
    if (!located)
        return std::unexpected(located.error());
    const QString path = *located;

    // Built-in themes (:/themes/*.json) have no variants and depend only on m_accentOverride.
    const bool cacheableBuiltin = isBuiltinPath(path) && m_accentOverride.isEmpty();
    static std::mutex builtinCacheMutex;
    static QHash<QString, Loaded> builtinCache;
    if (cacheableBuiltin) {
        std::lock_guard<std::mutex> lock(builtinCacheMutex);
        const auto it = builtinCache.constFind(path);
        if (it != builtinCache.cend())
            return it.value();
    }

    QStringList stack;
    const auto composed = compose(path, &stack);
    if (!composed)
        return std::unexpected(composed.error());
    QVariantMap merged = *composed;

    QVariantMap darkOverlay;
    QVariantMap lightOverlay;
    bool hasDark = false;
    bool hasLight = false;
    if (merged.contains(QStringLiteral("variants"))) {
        const QVariantMap variants = merged.take(QStringLiteral("variants")).toMap();
        if (variants.contains(QStringLiteral("dark"))) {
            darkOverlay = variants.value(QStringLiteral("dark")).toMap();
            stripOverlayMeta(&darkOverlay);
            hasDark = true;
        }
        if (variants.contains(QStringLiteral("light"))) {
            lightOverlay = variants.value(QStringLiteral("light")).toMap();
            stripOverlayMeta(&lightOverlay);
            hasLight = true;
        }
    }
    if (QFileInfo(path).fileName() == QLatin1String("theme.json") && !path.startsWith(QLatin1Char(':'))) {
        const QDir dir = QFileInfo(path).dir();
        const auto loadSide = [&](const char *fileName, QVariantMap *overlay, bool *present) -> Expected<> {
            const QString sidePath = dir.filePath(QLatin1String(fileName));
            if (!QFile::exists(sidePath))
                return {};
            if (QFileInfo(sidePath).isSymLink()) {
                const QString message = QStringLiteral("refusing to read variant symlink %1").arg(sidePath);
                qWarning("theme: %s", qPrintable(message));
                return std::unexpected(message);
            }
            const auto parsed = readObject(sidePath);
            if (!parsed)
                return std::unexpected(parsed.error());
            QVariantMap side = *parsed;
            if (const auto valid = validateOverlay(side, sidePath); !valid)
                return std::unexpected(valid.error());
            stripOverlayMeta(&side);
            *overlay = deepMerge(*overlay, side).toMap();
            *present = true;
            return {};
        };
        if (const auto dark = loadSide("theme.dark.json", &darkOverlay, &hasDark); !dark)
            return std::unexpected(dark.error());
        if (const auto light = loadSide("theme.light.json", &lightOverlay, &hasLight); !light)
            return std::unexpected(light.error());
    }

    const bool hasVariants = hasDark && hasLight;
    QString declared = merged.value(QStringLiteral("variant")).toString();
    if (declared != QLatin1String("dark") && declared != QLatin1String("light"))
        declared.clear();
    if (hasVariants) {
        const QString side = m_requestedVariant == QLatin1String("light") ? QStringLiteral("light")
                                                                           : QStringLiteral("dark");
        merged = deepMerge(merged, side == QLatin1String("light") ? lightOverlay : darkOverlay).toMap();
        declared = side;
    } else if (hasDark || hasLight) {
        merged = deepMerge(merged, hasDark ? darkOverlay : lightOverlay).toMap();
        if (declared.isEmpty())
            declared = hasDark ? QStringLiteral("dark") : QStringLiteral("light");
    } else if (declared.isEmpty()) {
        declared = QStringLiteral("dark");
    }
    merged.insert(QStringLiteral("variant"), declared);

    const int schemaVersion = merged.value(QStringLiteral("schemaVersion")).toInt();
    if (!isBuiltinPath(path)) {
        const QVariantMap defaults = readObject(
            QString::fromLatin1(declared == QLatin1String("light") ? kLightResource : kDarkResource))
                                         .value_or(QVariantMap());
        merged = deepMerge(defaults, merged).toMap();
    }
    merged.insert(QStringLiteral("schemaVersion"), std::max(schemaVersion, kThemeSchemaVersion));

    QString leafName = readThemeName(path);
    if (leafName.isEmpty())
        leafName = fallbackName(path);
    merged.insert(QStringLiteral("name"), leafName);

    if (!m_accentOverride.isEmpty()) {
        const QColor accent(m_accentOverride);
        const QString foreground = accent.lightnessF() > 0.55 ? QStringLiteral("#1a1a1a") : QStringLiteral("#ffffff");
        QVariantMap palette = merged.value(QStringLiteral("palette")).toMap();
        palette.insert(QStringLiteral("primary"), m_accentOverride);
        palette.insert(QStringLiteral("primaryForeground"), foreground);
        merged.insert(QStringLiteral("palette"), palette);
        QVariantMap semantic = merged.value(QStringLiteral("semantic")).toMap();
        semantic.insert(QStringLiteral("primary"), m_accentOverride);
        semantic.insert(QStringLiteral("primaryForeground"), foreground);
        merged.insert(QStringLiteral("semantic"), semantic);
    }

    QStringList refs;
    const QVariant resolved = resolveTree(merged, merged, &refs, QString(), path);
    const QVariant coerced = coerceTree(resolved, QString(), path);
    if (coerced.typeId() != QMetaType::QVariantMap) {
        const QString message = QStringLiteral("theme did not resolve to an object");
        qWarning("theme: %s (%s)", qPrintable(message), qPrintable(path));
        return std::unexpected(message);
    }

    Loaded loaded;
    loaded.document = coerced.toMap();
    loaded.path = isBuiltinPath(path) ? path : QFileInfo(path).absoluteFilePath();
    loaded.name = loaded.document.value(QStringLiteral("name")).toString();
    loaded.variant = declared;
    loaded.hasVariants = hasVariants;
    loaded.schemaVersion = schemaVersion;
    loaded.user = !isBuiltinPath(loaded.path);
    loaded.document.insert(QStringLiteral("variant"), declared);
    if (cacheableBuiltin) {
        std::lock_guard<std::mutex> lock(builtinCacheMutex);
        builtinCache.insert(path, loaded);
    }
    return loaded;
}

void ThemeManager::apply(const Loaded &loaded)
{
    const QString previousVariant = m_effectiveVariant;
    const bool previousFollows = appearanceFollowsTheme();

    m_currentTheme = loaded.name;
    m_sourcePath = loaded.path;
    m_userTheme = loaded.user;
    m_hasVariants = loaded.hasVariants;
    m_effectiveVariant = loaded.variant.isEmpty() ? QStringLiteral("dark") : loaded.variant;
    m_resolved = loaded.document;
    const QString warning = loaded.schemaVersion > kThemeSchemaVersion
                                ? QStringLiteral("“%1” was made for a newer version of Drift. "
                                                 "Some parts may look wrong until you update.")
                                      .arg(loaded.name)
                                : QString();
    if (warning != m_lastWarning) {
        m_lastWarning = warning;
        if (!warning.isEmpty())
            qWarning("theme: %s uses schemaVersion %d, this build reads %d", qPrintable(loaded.path),
                     loaded.schemaVersion, kThemeSchemaVersion);
        emit lastWarningChanged();
    }
    if (loaded.path == QLatin1String(kDarkResource))
        m_builtinDark = loaded.document;
    else if (loaded.path == QLatin1String(kLightResource))
        m_builtinLight = loaded.document;

    QQmlPropertyMap *maps[] = {
        m_palette, m_semantic, m_components, m_metrics, m_typography, m_motion, m_window,
    };
    for (int i = 0; i < kGroups.size(); ++i)
        syncMap(maps[i], loaded.document.value(kGroups.at(i)).toMap());
    m_tokens->load(loaded.document);

    refreshFonts();
    updateWatch();
    emit themeChanged();
    emit availableThemesChanged();
    // setVariant/select/session override all land here. Emit only for a real
    // change so Theme.darkMode is not re-entered while it is writing the side back.
    if (m_effectiveVariant != previousVariant)
        emit effectiveVariantChanged();
    if (appearanceFollowsTheme() != previousFollows)
        emit appearanceFollowsThemeChanged();
}

namespace {

// Empty when the theme names nothing or a family that is not installed. Generic names are
// fontconfig/Qt aliases, never listed by QFontDatabase::families(), but always resolve.
QString installedFamily(const QVariant &value, const char *key)
{
    const QString family = value.toString().trimmed();
    if (family.isEmpty())
        return {};
    static const QStringList generic = {QStringLiteral("sans-serif"), QStringLiteral("serif"),
                                        QStringLiteral("monospace")};
    if (generic.contains(family, Qt::CaseInsensitive))
        return family;
    if (QFontDatabase::families().contains(family, Qt::CaseInsensitive))
        return family;
    qWarning("theme: typography.%s \"%s\" is not installed, using the default", key,
             qPrintable(family));
    return {};
}

} // namespace

void ThemeManager::refreshFonts()
{
    const QString family = installedFamily(m_typography->value(QStringLiteral("fontFamily")), "fontFamily");
    QString mono = installedFamily(m_typography->value(QStringLiteral("monoFontFamily")), "monoFontFamily");
    if (mono.isEmpty())
        mono = QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
    if (family == m_fontFamily && mono == m_monoFontFamily)
        return;
    m_fontFamily = family;
    m_monoFontFamily = mono;
    emit fontsChanged();
}

void ThemeManager::updateWatch()
{
    const QStringList watchedFiles = m_watcher.files();
    if (!watchedFiles.isEmpty())
        m_watcher.removePaths(watchedFiles);
    const QStringList watchedDirs = m_watcher.directories();
    if (!watchedDirs.isEmpty())
        m_watcher.removePaths(watchedDirs);
    if (!m_hotReload || m_sourcePath.isEmpty() || m_sourcePath.startsWith(QLatin1Char(':')))
        return;

    QStringList paths;
    if (QFile::exists(m_sourcePath))
        paths.append(m_sourcePath);
    if (isFolderTheme(m_sourcePath)) {
        const QFileInfo source(m_sourcePath);
        paths.append(source.dir().absolutePath());
        const QString darkSide = source.dir().filePath(QStringLiteral("theme.dark.json"));
        const QString lightSide = source.dir().filePath(QStringLiteral("theme.light.json"));
        if (QFile::exists(darkSide))
            paths.append(darkSide);
        if (QFile::exists(lightSide))
            paths.append(lightSide);
        const QString qmlDirPath = themeQmlDirectory(m_sourcePath);
        if (QDir(qmlDirPath).exists()) {
            paths.append(qmlDirPath);
            const QDir qmlDir(qmlDirPath);
            const QFileInfoList qmlFiles = qmlDir.entryInfoList({QStringLiteral("*.qml")}, QDir::Files);
            for (const QFileInfo &qmlFile : qmlFiles)
                paths.append(qmlFile.absoluteFilePath());
        }
    }
    if (!paths.isEmpty())
        m_watcher.addPaths(paths);
}

void ThemeManager::onThemeFileChanged(const QString &path)
{
    if (!m_hotReload || m_inReload || !isThemeWatchPath(path))
        return;
    m_inReload = true;
    reload();
    m_inReload = false;
}

QList<ThemePickerEntry> ThemeManager::themes() const
{
    QList<ThemePickerEntry> list;
    for (const BuiltinTheme &theme : kBuiltinThemes)
        list.append(themeRecord(QString::fromLatin1(theme.id), QString::fromLatin1(theme.resource), true));

    const QDir dir(userThemesDirectory());
    if (!dir.exists())
        return list;

    QStringList seen;
    const QFileInfoList entries = dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &info : entries) {
        QString path;
        QString fallback;
        if (info.isDir()) {
            path = info.filePath() + QStringLiteral("/theme.json");
            if (!QFile::exists(path))
                continue;
            fallback = info.fileName();
        } else if (info.suffix().compare(QLatin1String("json"), Qt::CaseInsensitive) == 0) {
            path = info.absoluteFilePath();
            fallback = info.completeBaseName();
        } else {
            continue;
        }
        QString name = readThemeName(path);
        if (name.isEmpty())
            name = fallback;
        if (!isSafeThemeId(name) || seen.contains(name))
            continue;
        seen.append(name);
        list.append(themeRecord(name, path, false));
    }
    return list;
}

ThemePickerEntry ThemeManager::themeRecord(const QString &id, const QString &path, bool builtIn) const
{
    const QVariantMap raw = readObject(path, false).value_or(QVariantMap());
    QString name = raw.value(QStringLiteral("name")).toString().trimmed();
    if (name.isEmpty())
        name = id;

    bool hasDarkFile = false;
    bool hasLightFile = false;
    if (!builtIn && QFileInfo(path).fileName() == QLatin1String("theme.json")) {
        const QDir dir = QFileInfo(path).dir();
        hasDarkFile = QFile::exists(dir.filePath(QStringLiteral("theme.dark.json")));
        hasLightFile = QFile::exists(dir.filePath(QStringLiteral("theme.light.json")));
    }
    const QVariantMap variants = raw.value(QStringLiteral("variants")).toMap();
    const bool hasDark = variants.contains(QStringLiteral("dark")) || hasDarkFile;
    const bool hasLight = variants.contains(QStringLiteral("light")) || hasLightFile;
    QString variant = raw.value(QStringLiteral("variant")).toString();
    if (variant != QLatin1String("dark") && variant != QLatin1String("light"))
        variant = (hasLight && !hasDark) ? QStringLiteral("light") : QStringLiteral("dark");

    bool translucent = false;
    if (raw.contains(QStringLiteral("window")))
        translucent = raw.value(QStringLiteral("window")).toMap().value(QStringLiteral("translucent")).toBool();

    ThemePickerEntry row;
    row.id = id;
    row.name = name;
    row.variant = variant;
    row.builtIn = builtIn;
    row.hasOverrides = !overrideSlots(id).isEmpty();
    row.trusted = isThemeTrusted(id);
    row.path = builtIn ? path : QFileInfo(path).absoluteFilePath();
    row.hasVariants = hasDark && hasLight;
    row.translucent = translucent;
    return row;
}

ThemePreviewColors ThemeManager::previewColors(const QString &id) const
{
    const QString key = id.trimmed();
    const QString which = (key.isEmpty() || key == QLatin1String("system"))
                              ? (m_requestedVariant == QLatin1String("light") ? QStringLiteral("light")
                                                                              : QStringLiteral("dark"))
                              : key;
    const auto loaded = readTheme(which);
    if (!loaded)
        return {};
    ThemePreviewColors colors;
    colors.surface = lookupPath(loaded->document, QStringLiteral("semantic.surface.app"));
    colors.panel = lookupPath(loaded->document, QStringLiteral("semantic.surface.panel"));
    colors.accent = lookupPath(loaded->document, QStringLiteral("semantic.accent"));
    colors.foreground = lookupPath(loaded->document, QStringLiteral("semantic.foreground"));
    colors.primary = lookupPath(loaded->document, QStringLiteral("semantic.primary"));
    return colors;
}

bool ThemeManager::select(const QString &id)
{
    const QString choice = id.trimmed();
    if (choice.isEmpty()) {
        setLastError(QStringLiteral("empty theme selection"));
        return false;
    }
    if (choice == QLatin1String("system")) {
        const QString side = m_requestedVariant == QLatin1String("light") ? QStringLiteral("light")
                                                                           : QStringLiteral("dark");
        m_sessionOverride = false;
        m_selection = QStringLiteral("system");
        writeSelection();
        bool ok = true;
        if (m_userTheme || m_currentTheme != side)
            ok = loadTheme(side);
        else
            setLastError({});
        emit selectionChanged();
        return ok;
    }
    if (choice == QLatin1String("dark") || choice == QLatin1String("light")) {
        m_sessionOverride = false;
        m_requestedVariant = choice;
        m_selection = choice;
        writeSelection();
        const bool ok = loadTheme(choice);
        emit selectionChanged();
        return ok;
    }

    const auto loaded = readTheme(choice);
    if (!loaded) {
        setLastError(loaded.error().isEmpty() ? QStringLiteral("unknown theme \"%1\"").arg(choice) : loaded.error());
        return false;
    }
    if (loaded->user && !isSafeThemeId(loaded->name)) {
        setLastError(QStringLiteral("theme name \"%1\" cannot be selected").arg(loaded->name));
        return false;
    }
    m_sessionOverride = false;
    m_selection = loaded->user ? loaded->name : choice;
    writeSelection();
    apply(*loaded);
    setLastError({});
    emit selectionChanged();
    return true;
}

Expected<QByteArray> ThemeManager::themeTemplate(const QString &id, const QString &name, bool starter) const
{
    if (!isSafeThemeId(name))
        return std::unexpected(QStringLiteral("theme name \"%1\" cannot be installed").arg(name));
    const auto loaded = readTheme(id);
    if (!loaded)
        return std::unexpected(loaded.error());

    QVariantMap doc;
    if (starter) {
        doc.insert(QStringLiteral("extends"), id);
        doc.insert(QStringLiteral("variant"), loaded->variant);
        const QVariantMap palette = loaded->document.value(QStringLiteral("palette")).toMap();
        QVariantMap core;
        for (const QString &key : kStarterPaletteKeys) {
            if (palette.contains(key))
                core.insert(key, palette.value(key));
        }
        doc.insert(QStringLiteral("palette"), core);
        for (const char *group : {"metrics", "typography", "motion", "window"}) {
            const QString key = QLatin1String(group);
            if (loaded->document.contains(key))
                doc.insert(key, loaded->document.value(key));
        }
    } else {
        doc = loaded->document;
    }
    doc.insert(QStringLiteral("name"), name);
    doc.insert(QStringLiteral("schemaVersion"), std::max(loaded->schemaVersion, kThemeSchemaVersion));
    return themeFileBytes(doc);
}

QUrl ThemeManager::themesFolderUrl() const
{
    const QString dir = userThemesDirectory();
    QDir().mkpath(dir);
    return QUrl::fromLocalFile(QDir(dir).absolutePath());
}

bool ThemeManager::exportTheme(const QUrl &file)
{
    if (m_resolved.isEmpty()) {
        setLastError(QStringLiteral("no theme is loaded"));
        return false;
    }

    QVariantMap doc = m_resolved;
    doc.remove(QStringLiteral("extends"));
    doc.remove(QStringLiteral("variants"));
    const QByteArray bytes = themeFileBytes(doc);

    // Android's save dialog returns a content:// URI. QSaveFile cannot open one;
    // the document already exists and Qt's content file engine truncates it.
    if (AndroidUri::isContentUri(file)) {
        const std::unique_ptr<QFile> out = AndroidUri::openForWrite(file);
        if (!out || out->write(bytes) != bytes.size() || !out->flush()) {
            const QString detail = out ? QStringLiteral(": ") + out->errorString() : QString();
            setLastError(QStringLiteral("cannot write %1%2").arg(file.toString(), detail));
            return false;
        }
        setLastError({});
        return true;
    }

    QString path;
    if (file.isLocalFile())
        path = file.toLocalFile();
    else if (file.scheme().isEmpty())
        path = file.toString();
    if (path.isEmpty()) {
        setLastError(QStringLiteral("export path is not a local file"));
        return false;
    }
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly)) {
        setLastError(QStringLiteral("cannot write %1: %2").arg(path, out.errorString()));
        return false;
    }
    if (out.write(bytes) != bytes.size() || !out.commit()) {
        setLastError(QStringLiteral("cannot write %1: %2").arg(path, out.errorString()));
        return false;
    }
    setLastError({});
    return true;
}

bool ThemeManager::removeTheme(const QString &id)
{
    const QString theme = id.trimmed();
    if (theme.isEmpty() || isBuiltinId(theme) || theme == QLatin1String("system")) {
        setLastError(QStringLiteral("built-in themes cannot be removed"));
        return false;
    }
    const auto found = pathForThemeName(theme);
    if (!found || isBuiltinPath(*found)) {
        setLastError(!found ? found.error() : QStringLiteral("unknown theme \"%1\"").arg(theme));
        return false;
    }
    if (const auto removed = removeInstalled(*found); !removed) {
        setLastError(removed.error());
        return false;
    }
    setThemeTrusted(theme, false);
    if (m_selection == theme || m_currentTheme == theme) {
        const QString side = m_requestedVariant == QLatin1String("light") ? QStringLiteral("light")
                                                                           : QStringLiteral("dark");
        m_sessionOverride = false;
        m_selection = QStringLiteral("system");
        writeSelection();
        loadTheme(side);
        emit selectionChanged();
    }
    emit availableThemesChanged();
    setLastError({});
    return true;
}

Expected<> ThemeManager::removeInstalled(const QString &path) const
{
    const QString root = QFileInfo(userThemesDirectory()).absoluteFilePath();
    const QFileInfo info(path);
    if (info.isSymLink())
        return std::unexpected(QStringLiteral("refusing to delete a symlink"));
    const QString canonical = info.canonicalFilePath();
    if (canonical.isEmpty() || canonical == root || !canonical.startsWith(root + QLatin1Char('/')))
        return std::unexpected(QStringLiteral("theme is outside the themes directory"));
    if (info.fileName() == QLatin1String("theme.json")) {
        const QString dirPath = info.dir().canonicalPath();
        if (dirPath.isEmpty() || dirPath == root || !dirPath.startsWith(root + QLatin1Char('/')))
            return std::unexpected(QStringLiteral("theme is outside the themes directory"));
        if (!QDir(dirPath).removeRecursively())
            return std::unexpected(QStringLiteral("cannot remove %1").arg(dirPath));
        return {};
    }
    if (!QFile::remove(canonical))
        return std::unexpected(QStringLiteral("cannot remove %1").arg(canonical));
    return {};
}

QString ThemeManager::importTheme(const QUrl &url, bool replace)
{
    QTemporaryDir scratch;
    if (!scratch.isValid()) {
        setLastError(QStringLiteral("cannot create a temporary directory"));
        return {};
    }

    QString path;
    if (url.isLocalFile())
        path = url.toLocalFile();
    else if (url.scheme().isEmpty())
        path = url.toString();
    else {
        // content:// (and any other non-file URL Qt can open). The bytes are read
        // here and staged under a name that keeps the .json/.zip suffix importLocal
        // switches on.
        const std::unique_ptr<QFile> input = AndroidUri::openForRead(url);
        if (!input) {
            setLastError(QStringLiteral("cannot open %1").arg(url.toString()));
            return {};
        }
        const QByteArray data = input->read(kMaxThemeTotalBytes + 1);
        if (data.size() > kMaxThemeTotalBytes) {
            setLastError(QStringLiteral("theme file is too large"));
            return {};
        }
        path = scratch.filePath(stagedThemeFileName(url, data));
        QFile out(path);
        if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size()) {
            setLastError(QStringLiteral("cannot stage the theme file"));
            return {};
        }
    }
    if (path.isEmpty()) {
        setLastError(QStringLiteral("no theme file"));
        return {};
    }
    const QString id = importLocal(path, replace);
    if (id.isEmpty())
        return id;
    if (replace) {
        setThemeTrusted(id, false);
        if (m_currentTheme == id)
            reload();
    }
    emit availableThemesChanged();
    return id;
}

QString ThemeManager::importLocal(const QString &path, bool replace)
{
    const QFileInfo info(path);
    if (!info.exists()) {
        setLastError(QStringLiteral("theme file not found: %1").arg(path));
        return {};
    }
    if (info.isSymLink()) {
        setLastError(QStringLiteral("refusing to import a symlink"));
        return {};
    }

    auto acceptDirectory = [&](const QString &dir) {
        const QString themeFile = QDir(dir).filePath(QStringLiteral("theme.json"));
        if (!QFile::exists(themeFile)) {
            setLastError(QStringLiteral("no theme.json in %1").arg(dir));
            return QString();
        }
        if (QFileInfo(themeFile).isSymLink()) {
            setLastError(QStringLiteral("refusing to import a symlink"));
            return QString();
        }
        const QDir qmlDir(QDir(dir).filePath(QStringLiteral("qml")));
        if (qmlDir.exists()) {
            if (QFileInfo(qmlDir.absolutePath()).isSymLink()) {
                setLastError(QStringLiteral("refusing to import a symlinked qml directory"));
                return QString();
            }
            const QFileInfoList qmlFiles = qmlDir.entryInfoList({QStringLiteral("*.qml")}, QDir::Files);
            for (const QFileInfo &qmlFile : qmlFiles) {
                if (qmlFile.isSymLink() || !isValidSlotName(qmlFile.completeBaseName())) {
                    setLastError(QStringLiteral("theme qml override is not allowed: %1").arg(qmlFile.fileName()));
                    return QString();
                }
                const QString qmlRoot = QFileInfo(qmlDir.absolutePath()).canonicalFilePath();
                const QString qmlPath = qmlFile.canonicalFilePath();
                if (qmlRoot.isEmpty() || !qmlPath.startsWith(qmlRoot + QLatin1Char('/'))) {
                    setLastError(QStringLiteral("theme qml override escapes the theme folder"));
                    return QString();
                }
            }
        }
        const auto loaded = readTheme(dir);
        if (!loaded) {
            setLastError(loaded.error().isEmpty() ? QStringLiteral("invalid theme") : loaded.error());
            return QString();
        }
        if (!isSafeThemeId(loaded->name)) {
            setLastError(QStringLiteral("theme name \"%1\" cannot be installed").arg(loaded->name));
            return QString();
        }
        if (const auto installed = installDirectory(dir, loaded->name, replace); !installed) {
            setLastError(installed.error());
            return QString();
        }
        setLastError({});
        return loaded->name;
    };

    if (info.isDir())
        return acceptDirectory(info.absoluteFilePath());

    const QString suffix = info.suffix().toLower();
    if (suffix == QLatin1String("zip")) {
        QTemporaryDir extracted;
        if (!extracted.isValid()) {
            setLastError(QStringLiteral("cannot create a temporary directory"));
            return {};
        }
        if (const auto extract = extractZipTheme(info.absoluteFilePath(), extracted.path()); !extract) {
            setLastError(extract.error().isEmpty() ? QStringLiteral("cannot read the theme archive") : extract.error());
            return {};
        }
        return acceptDirectory(extracted.path());
    }
    if (suffix != QLatin1String("json")) {
        setLastError(QStringLiteral("theme import must be a .json file, a folder, or a .zip"));
        return {};
    }
    if (info.size() > kMaxThemeFileBytes) {
        setLastError(QStringLiteral("theme file is too large"));
        return {};
    }

    const auto loaded = readTheme(info.absoluteFilePath());
    if (!loaded) {
        setLastError(loaded.error().isEmpty() ? QStringLiteral("invalid theme") : loaded.error());
        return {};
    }
    if (!isSafeThemeId(loaded->name)) {
        setLastError(QStringLiteral("theme name \"%1\" cannot be installed").arg(loaded->name));
        return {};
    }
    if (const auto installed = installJsonFile(info.absoluteFilePath(), loaded->name, replace); !installed) {
        setLastError(installed.error());
        return {};
    }
    setLastError({});
    return loaded->name;
}

Expected<> ThemeManager::installJsonFile(const QString &sourceFile, const QString &id, bool replace) const
{
    const QString root = userThemesDirectory();
    if (!QDir().mkpath(root))
        return std::unexpected(QStringLiteral("cannot create the themes directory"));
    const QString dest = QDir(root).filePath(id + QStringLiteral(".json"));
    const QString destDir = QDir(root).filePath(id);
    if (QFileInfo::exists(dest) || QFileInfo(destDir).exists()) {
        if (!replace)
            return std::unexpected(QStringLiteral("theme \"%1\" is already installed").arg(id));
        const QString existing = QFileInfo::exists(dest) ? dest : QDir(destDir).filePath(QStringLiteral("theme.json"));
        if (const auto removed = removeInstalled(existing); !removed)
            return std::unexpected(removed.error());
    }
    if (!pathIsInside(root, dest))
        return std::unexpected(QStringLiteral("theme id escapes the themes directory"));
    if (!QFile::copy(sourceFile, dest))
        return std::unexpected(QStringLiteral("cannot copy theme to %1").arg(dest));
    return {};
}

Expected<> ThemeManager::installDirectory(const QString &sourceDir, const QString &id, bool replace) const
{
    const QString root = userThemesDirectory();
    if (!QDir().mkpath(root))
        return std::unexpected(QStringLiteral("cannot create the themes directory"));
    const QString dest = QDir(root).filePath(id);
    const QString destFile = QDir(root).filePath(id + QStringLiteral(".json"));
    if (QFileInfo::exists(dest) || QFileInfo::exists(destFile)) {
        if (!replace)
            return std::unexpected(QStringLiteral("theme \"%1\" is already installed").arg(id));
        const QString existing = QFileInfo::exists(destFile) ? destFile : QDir(dest).filePath(QStringLiteral("theme.json"));
        if (const auto removed = removeInstalled(existing); !removed)
            return std::unexpected(removed.error());
    }
    if (!pathIsInside(root, dest) || !QDir().mkpath(dest))
        return std::unexpected(QStringLiteral("cannot create %1").arg(dest));

    const auto copyChecked = [&](const QString &from, const QString &to) -> Expected<> {
        const QFileInfo fromInfo(from);
        if (fromInfo.isSymLink())
            return std::unexpected(QStringLiteral("refusing to copy a symlink"));
        if (fromInfo.size() > kMaxThemeFileBytes)
            return std::unexpected(QStringLiteral("theme file is too large"));
        if (!pathIsInside(dest, to) || !QFile::copy(from, to))
            return std::unexpected(QStringLiteral("cannot copy %1").arg(fromInfo.fileName()));
        return {};
    };
    const auto cleanup = [&]() { QDir(dest).removeRecursively(); };

    if (const auto copied = copyChecked(QDir(sourceDir).filePath(QStringLiteral("theme.json")),
                                        QDir(dest).filePath(QStringLiteral("theme.json")));
        !copied) {
        cleanup();
        return std::unexpected(copied.error());
    }
    for (const char *sideName : {"theme.dark.json", "theme.light.json"}) {
        const QString from = QDir(sourceDir).filePath(QLatin1String(sideName));
        if (!QFile::exists(from))
            continue;
        if (const auto copied = copyChecked(from, QDir(dest).filePath(QLatin1String(sideName))); !copied) {
            cleanup();
            return std::unexpected(copied.error());
        }
    }
    const QDir qmlDir(QDir(sourceDir).filePath(QStringLiteral("qml")));
    if (qmlDir.exists() && !QFileInfo(qmlDir.absolutePath()).isSymLink()) {
        const QString qmlDest = QDir(dest).filePath(QStringLiteral("qml"));
        if (!QDir().mkpath(qmlDest)) {
            cleanup();
            return std::unexpected(QStringLiteral("cannot create %1").arg(qmlDest));
        }
        const QFileInfoList qmlFiles = qmlDir.entryInfoList({QStringLiteral("*.qml")}, QDir::Files, QDir::Name);
        for (const QFileInfo &qmlFile : qmlFiles) {
            if (!isValidSlotName(qmlFile.completeBaseName()))
                continue;
            if (const auto copied = copyChecked(qmlFile.absoluteFilePath(), QDir(qmlDest).filePath(qmlFile.fileName()));
                !copied) {
                cleanup();
                return std::unexpected(copied.error());
            }
        }
    }
    return {};
}

Expected<> ThemeManager::extractZipTheme(const QString &zipPath, const QString &destDir) const
{
    QFile file(zipPath);
    if (!file.open(QIODevice::ReadOnly)) {
        return std::unexpected(QStringLiteral("cannot open %1: %2").arg(zipPath, file.errorString()));
    }
    if (const auto safe = zipIsSafe(file); !safe)
        return std::unexpected(safe.error());

    const auto zipEntries = drift::zip::readEntries(file);
    if (!zipEntries)
        return std::unexpected(zipEntries.error());
    const QList<drift::zip::Entry> entries = *zipEntries;

    struct Item
    {
        QString relative;
        drift::zip::Entry entry;
    };
    QList<Item> items;
    for (const drift::zip::Entry &entry : entries) {
        if (entry.isDir || isJunkZipPath(entry.path))
            continue;
        items.append({entry.path, entry});
    }

    QString prefix;
    if (!items.isEmpty()) {
        const int slash = items.first().relative.indexOf(QLatin1Char('/'));
        if (slash > 0) {
            const QString candidate = items.first().relative.left(slash + 1);
            bool shared = true;
            for (const Item &item : items) {
                if (!item.relative.startsWith(candidate)) {
                    shared = false;
                    break;
                }
            }
            if (shared)
                prefix = candidate;
        }
    }

    QStringList relatives;
    relatives.reserve(items.size());
    for (const Item &item : items)
        relatives.append(item.relative.mid(prefix.size()));
    bool hasThemeJson = false;
    for (const QString &relative : relatives) {
        if (relative == QLatin1String("theme.json"))
            hasThemeJson = true;
    }

    if (!QDir().mkpath(destDir)) {
        return std::unexpected(QStringLiteral("cannot create a temporary directory"));
    }

    bool wroteTheme = false;
    bool wroteLoneJson = false;
    qint64 total = 0;
    for (int i = 0; i < items.size(); ++i) {
        const QString relative = relatives.at(i);
        if (relative.isEmpty())
            continue;
        const bool allowed = isAllowedThemeRelative(relative);
        const bool loneJson = !hasThemeJson && !relative.contains(QLatin1Char('/'))
                              && relative.endsWith(QLatin1String(".json"), Qt::CaseInsensitive);
        if (!allowed && !loneJson)
            continue;
        if (loneJson && wroteLoneJson) {
            return std::unexpected(QStringLiteral("archive has more than one theme file"));
        }

        QByteArray data;
        if (!drift::zip::extractEntry(file, items.at(i).entry, data)) {
            return std::unexpected(QStringLiteral("cannot extract %1").arg(items.at(i).relative));
        }
        if (data.size() > kMaxThemeFileBytes || total + data.size() > kMaxThemeTotalBytes) {
            return std::unexpected(QStringLiteral("theme archive is too large"));
        }
        total += data.size();

        const QString outRelative = loneJson ? QStringLiteral("theme.json") : relative;
        const QString outPath = QDir(destDir).filePath(outRelative);
        if (!pathIsInside(destDir, outPath)) {
            return std::unexpected(QStringLiteral("theme archive path escapes the destination"));
        }
        if (!QDir().mkpath(QFileInfo(outPath).path())) {
            return std::unexpected(QStringLiteral("cannot create %1").arg(QFileInfo(outPath).path()));
        }
        QFile out(outPath);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(data) != data.size()) {
            return std::unexpected(QStringLiteral("cannot write %1").arg(outRelative));
        }
        if (outRelative == QLatin1String("theme.json"))
            wroteTheme = true;
        if (loneJson)
            wroteLoneJson = true;
    }
    if (!wroteTheme) {
        return std::unexpected(QStringLiteral("archive does not contain a theme"));
    }
    return {};
}

#include "moc_ThemeManager.cpp"
