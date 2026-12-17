#pragma once

#include "core/base/Expected.h"

#include <QFileSystemWatcher>
#include <QObject>
#include <QQmlPropertyMap>
#include <QStringList>
#include <QUrl>
#include <QVariant>
#include <QtQml/qqmlregistration.h>


class QJSEngine;
class QQmlEngine;
class ThemeTokens;

// One row of the theme picker and of the MCP list_themes reply.
struct ThemePickerEntry
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString variant MEMBER variant FINAL)
    Q_PROPERTY(bool builtIn MEMBER builtIn FINAL)
    Q_PROPERTY(bool hasOverrides MEMBER hasOverrides FINAL)
    Q_PROPERTY(bool trusted MEMBER trusted FINAL)
    Q_PROPERTY(QString path MEMBER path FINAL)
    Q_PROPERTY(bool hasVariants MEMBER hasVariants FINAL)
    Q_PROPERTY(bool translucent MEMBER translucent FINAL)
public:
    QString id;
    QString name;
    QString variant;
    bool builtIn = false;
    bool hasOverrides = false;
    bool trusted = false;
    QString path;
    bool hasVariants = false;
    bool translucent = false;
    bool operator==(const ThemePickerEntry &) const = default;
};

// The swatch colours of a theme. Each is the token's own value (a colour), and is undefined
// when the theme does not exist.
struct ThemePreviewColors
{
    Q_GADGET
    Q_PROPERTY(QVariant surface MEMBER surface FINAL)
    Q_PROPERTY(QVariant panel MEMBER panel FINAL)
    Q_PROPERTY(QVariant accent MEMBER accent FINAL)
    Q_PROPERTY(QVariant foreground MEMBER foreground FINAL)
    Q_PROPERTY(QVariant primary MEMBER primary FINAL)
public:
    QVariant surface;
    QVariant panel;
    QVariant accent;
    QVariant foreground;
    QVariant primary;
    bool operator==(const ThemePreviewColors &) const = default;
};

// One JSON theme document, exposed as a fixed set of QQmlPropertyMaps.
//
// The map objects themselves stay put across loadTheme() / setVariant(). Values
// are pushed with insert(), so a QML binding to ThemeManager.semantic.panel.border
// (or Theme.c.button.primary.background, once a component group exists) keeps
// watching the same object and updates when that key changes. Replacing the map
// would drop those subscriptions.
class ThemeManager : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(QQmlPropertyMap *palette READ palette CONSTANT FINAL)
    Q_PROPERTY(QQmlPropertyMap *semantic READ semantic CONSTANT FINAL)
    Q_PROPERTY(QQmlPropertyMap *components READ components CONSTANT FINAL)
    Q_PROPERTY(QQmlPropertyMap *metrics READ metrics CONSTANT FINAL)
    Q_PROPERTY(QQmlPropertyMap *typography READ typography CONSTANT FINAL)
    Q_PROPERTY(QQmlPropertyMap *motion READ motion CONSTANT FINAL)
    Q_PROPERTY(QQmlPropertyMap *window READ window CONSTANT FINAL)
    // The same groups (minus palette) as typed objects, so qmlsc compiles the bindings and
    // qmllint knows the token names. Theme.c is tokens.components. Generated from the
    // built-ins by scripts/gen-theme-tokens.py.
    Q_PROPERTY(ThemeTokens *tokens READ tokens CONSTANT FINAL)
    Q_MOC_INCLUDE("ui/theme/ThemeTokens.h")
    Q_PROPERTY(QString currentTheme READ currentTheme NOTIFY themeChanged FINAL)
    Q_PROPERTY(QStringList availableThemes READ availableThemes NOTIFY availableThemesChanged FINAL)
    // "system" (follow Theme.darkMode), "dark", "light", or a user theme id.
    // Persisted as QSettings Theme/selection. Loaded once, in the constructor.
    Q_PROPERTY(QString selection READ selection NOTIFY selectionChanged FINAL)
    // "dark" or "light" of the theme currently on screen. Not themeChanged:
    // a token reload must not invalidate Theme.darkMode, which writes the
    // variant back through setVariant while that binding is evaluating.
    Q_PROPERTY(QString effectiveVariant READ effectiveVariant NOTIFY effectiveVariantChanged FINAL)
    // True when a single-variant user theme is on screen. Theme.darkMode then
    // follows effectiveVariant, and the light/dark toggle leaves the theme.
    Q_PROPERTY(bool appearanceFollowsTheme READ appearanceFollowsTheme NOTIFY appearanceFollowsThemeChanged FINAL)
    Q_PROPERTY(QList<ThemePickerEntry> themes READ themes NOTIFY availableThemesChanged FINAL)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged FINAL)
    // Set when the theme on screen declares a newer schemaVersion than this
    // build reads. It still loads; unknown keys are ignored.
    Q_PROPERTY(QString lastWarning READ lastWarning NOTIFY lastWarningChanged FINAL)
    // typography.fontFamily / monoFontFamily after checking they are installed. fontFamily is
    // empty when the theme leaves it unset or names a missing font: Theme.qml then uses the
    // bundled Inter UI. monoFontFamily falls back to the system fixed-width font.
    Q_PROPERTY(QString fontFamily READ fontFamily NOTIFY fontsChanged FINAL)
    Q_PROPERTY(QString monoFontFamily READ monoFontFamily NOTIFY fontsChanged FINAL)
    Q_PROPERTY(bool hotReload READ hotReload WRITE setHotReload NOTIFY hotReloadChanged FINAL)
    // "#RRGGBB" replacing semantic.primary (and a matching primaryForeground) on whatever theme is
    // active, or empty for the theme's own. QSettings Theme/accent.
    Q_PROPERTY(QString accentOverride READ accentOverride WRITE setAccentOverride NOTIFY accentOverrideChanged FINAL)

public:
    // Bump when a release adds tokens a theme author should know about or changes
    // what an existing key means. A document without schemaVersion predates the
    // field and reads as 0. Missing tokens are filled from the built-in of the
    // theme's variant whatever the version, so older themes keep working.
    static constexpr int kSchemaVersion = 1;

    explicit ThemeManager(QObject *parent = nullptr);

    // Process-wide instance QML binds to; a ThemeManager constructed anywhere else stays private.
    static ThemeManager *shared();
    static ThemeManager *create(QQmlEngine *, QJSEngine *);
    // One component block of the built-in "dark" or "light" theme, resolved, without building
    // a ThemeManager. For UI shown before the theme system is up (the startup splash).
    static QVariantMap builtinComponent(const QString &variant, const QString &component);

    QQmlPropertyMap *palette() const { return m_palette; }
    QQmlPropertyMap *semantic() const { return m_semantic; }
    QQmlPropertyMap *components() const { return m_components; }
    QQmlPropertyMap *metrics() const { return m_metrics; }
    QQmlPropertyMap *typography() const { return m_typography; }
    QQmlPropertyMap *motion() const { return m_motion; }
    QQmlPropertyMap *window() const { return m_window; }
    ThemeTokens *tokens() const { return m_tokens; }

    QString currentTheme() const { return m_currentTheme; }
    QStringList availableThemes() const;
    QString selection() const { return m_selection; }
    QString effectiveVariant() const { return m_effectiveVariant; }
    bool appearanceFollowsTheme() const { return m_userTheme && !m_hasVariants; }
    QList<ThemePickerEntry> themes() const;
    QString lastError() const { return m_lastError; }
    QString lastWarning() const { return m_lastWarning; }
    QString fontFamily() const { return m_fontFamily; }
    QString monoFontFamily() const { return m_monoFontFamily; }
    // Re-checks the theme's fonts against QFontDatabase. Call after fonts are registered at
    // runtime (a fonts addon install), since QFontDatabase does not signal it.
    void refreshFonts();
    bool hotReload() const { return m_hotReload; }
    void setHotReload(bool enabled);
    QString accentOverride() const { return m_accentOverride; }
    void setAccentOverride(const QString &color);

    Q_INVOKABLE QVariant token(const QString &dottedPath) const;
    // Built-in dark/light documents, independent of whichever theme is active.
    // Theme.qml uses this for the _dark / _light maps, which stay constant while
    // setVariant() swaps the live groups.
    Q_INVOKABLE QVariant builtinToken(const QString &variant, const QString &dottedPath) const;
    Q_INVOKABLE bool loadTheme(const QString &nameOrPath);
    Q_INVOKABLE void reload();
    // Applies a dark/light side. Selection "system" swaps the built-in. A
    // dual-variant user theme swaps its overlay and stays selected. A
    // single-variant user theme records the request and stays put, so this
    // never writes back into the value Theme.darkMode is bound to.
    // Selection "dark" or "light" is pinned and ignores the request.
    // A session override (applySessionOverride) is not replaced by a built-in.
    Q_INVOKABLE void setVariant(const QString &variant);
    // "system", "dark", "light", or a user theme id. Persists the choice.
    // Clears a session override: this is an explicit selection.
    Q_INVOKABLE bool select(const QString &id);
    // Loads nameOrPath for this process only. Does not write Theme/selection.
    // setVariant will not replace it with a built-in; a dual-variant document
    // still follows the requested side. select() ends the override.
    bool applySessionOverride(const QString &nameOrPath);
    // Applies DRIFT_THEME as a session override when it is set. Returns false when it
    // is unset or the theme fails to load.
    bool applyEnvironmentOverride();
    // Copies a .json file, a theme folder, or a .zip into the user themes
    // directory. Returns the new id, or empty and sets lastError. With replace,
    // an installed theme of the same name is overwritten and loses QML trust.
    Q_INVOKABLE QString importTheme(const QUrl &fileOrFolderOrZip, bool replace = false);
    // User themes only. The current selection falls back to system.
    Q_INVOKABLE bool removeTheme(const QString &id);
    // Fully resolved current theme, extends omitted, as a standalone JSON file.
    Q_INVOKABLE bool exportTheme(const QUrl &file);
    // JSON for theme `id` renamed to `name`, for editing outside Drift. Without
    // starter: every resolved token, like exportTheme. With starter: extends
    // `id` plus its resolved core palette, metrics, typography, motion and
    // window, a small file that tracks the base.
    [[nodiscard]] Expected<QByteArray> themeTemplate(const QString &id, const QString &name, bool starter) const;
    Q_INVOKABLE QUrl themesFolderUrl() const;
    // surface, panel, accent, foreground, primary for the swatch. Dual-variant
    // themes preview the side setVariant last requested.
    Q_INVOKABLE ThemePreviewColors previewColors(const QString &id) const;
    // File URL of qml/<slot>.qml when the current theme is a trusted folder
    // theme that contains that file. Empty for built-ins, single-file themes,
    // untrusted themes, and missing slots.
    Q_INVOKABLE QUrl overrideUrl(const QString &slot) const;
    Q_INVOKABLE bool isThemeTrusted(const QString &name) const;
    Q_INVOKABLE void setThemeTrusted(const QString &name, bool trusted);
    // Basenames of qml/*.qml in a folder theme, for the trust dialog.
    Q_INVOKABLE QStringList overrideSlots(const QString &name) const;

signals:
    void themeChanged();
    void effectiveVariantChanged();
    void appearanceFollowsThemeChanged();
    void hotReloadChanged();
    void accentOverrideChanged();
    void availableThemesChanged();
    void selectionChanged();
    void lastErrorChanged();
    void lastWarningChanged();
    void fontsChanged();

private:
    struct Loaded {
        QString name;
        QString path;
        QString variant;
        bool user = false;
        bool hasVariants = false;
        int schemaVersion = 0;
        QVariantMap document;
    };

    void setLastError(const QString &error);
    void writeSelection() const;
    void restorePersisted();
    ThemePickerEntry themeRecord(const QString &id, const QString &path, bool builtIn) const;
    QString importLocal(const QString &path, bool replace);
    [[nodiscard]] Expected<> installDirectory(const QString &sourceDir, const QString &id, bool replace) const;
    [[nodiscard]] Expected<> installJsonFile(const QString &sourceFile, const QString &id, bool replace) const;
    [[nodiscard]] Expected<> extractZipTheme(const QString &zipPath, const QString &destDir) const;
    [[nodiscard]] Expected<> removeInstalled(const QString &path) const;

    [[nodiscard]] Expected<QString> locate(const QString &nameOrPath) const;
    [[nodiscard]] Expected<QString> pathForThemeName(const QString &name) const;
    [[nodiscard]] Expected<QVariantMap> compose(const QString &path, QStringList *stack) const;
    [[nodiscard]] Expected<Loaded> readTheme(const QString &nameOrPath) const;
    void apply(const Loaded &loaded);
    void updateWatch();
    // Directory of qml overrides for a folder theme (theme.json). Empty otherwise.
    QString themeQmlDirectory(const QString &themeJsonPath) const;
    bool isFolderTheme(const QString &themeJsonPath) const;
    bool isThemeWatchPath(const QString &path) const;
    QStringList readTrustedThemes() const;
    void writeTrustedThemes(const QStringList &names);

    QQmlPropertyMap *m_palette = nullptr;
    QQmlPropertyMap *m_semantic = nullptr;
    QQmlPropertyMap *m_components = nullptr;
    QQmlPropertyMap *m_metrics = nullptr;
    QQmlPropertyMap *m_typography = nullptr;
    QQmlPropertyMap *m_motion = nullptr;
    QQmlPropertyMap *m_window = nullptr;
    ThemeTokens *m_tokens = nullptr;

    QFileSystemWatcher m_watcher;
    QString m_currentTheme;
    QString m_fontFamily;
    QString m_monoFontFamily;
    QString m_sourcePath;
    QString m_selection = QStringLiteral("system");
    QString m_effectiveVariant = QStringLiteral("dark");
    QString m_requestedVariant = QStringLiteral("dark");
    QString m_lastError;
    QString m_lastWarning;
    QString m_accentOverride;
    QVariantMap m_resolved;
    QVariantMap m_builtinDark;
    QVariantMap m_builtinLight;
    bool m_userTheme = false;
    bool m_hasVariants = false;
    bool m_hotReload = false;
    bool m_inReload = false;
    // DRIFT_THEME. The persisted selection stays as restorePersisted left it.
    bool m_sessionOverride = false;

private slots:
    void onThemeFileChanged(const QString &path);
};
