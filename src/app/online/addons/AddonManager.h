#pragma once

#include "app/online/addons/AddonCatalog.h"

#include <QHash>
#include <QMutex>
#include <QStringList>
#include <QObject>
#include <QUrl>
#include <QPointer>
#include <QVariantList>
#include <QWaitCondition>

#include <memory>
#include <optional>

class QNetworkAccessManager;

using drift::addon::AddonCatalog;
using drift::addon::RemoteAddon;

// The gadgets below are the QML and MCP face of AddonManager: plain data built by the manager.
struct AddonRequirement
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(bool installed MEMBER installed FINAL)
    Q_PROPERTY(QString reason MEMBER reason FINAL)
public:
    QString id;
    QString name;
    QString kind;
    bool installed = false;
    QString reason;
    bool operator==(const AddonRequirement &) const = default;
};

struct AddonRecommendation
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString reason MEMBER reason FINAL)
    Q_PROPERTY(bool installed MEMBER installed FINAL)
public:
    QString id;
    QString name;
    QString reason;
    bool installed = false;
    bool operator==(const AddonRecommendation &) const = default;
};

struct AddonImage
{
    Q_GADGET
    Q_PROPERTY(QString src MEMBER src FINAL)
    Q_PROPERTY(QString caption MEMBER caption FINAL)
    Q_PROPERTY(int width MEMBER width FINAL)
    Q_PROPERTY(int height MEMBER height FINAL)
public:
    QString src;
    QString caption;
    int width = 0;
    int height = 0;
    bool operator==(const AddonImage &) const = default;
};

struct AddonUnlock
{
    Q_GADGET
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString location MEMBER location FINAL)
public:
    QString label;
    QString location;
    bool operator==(const AddonUnlock &) const = default;
};

struct AddonLink
{
    Q_GADGET
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(QString url MEMBER url FINAL)
public:
    QString label;
    QString url;
    bool operator==(const AddonLink &) const = default;
};

// One row of AddonManager::catalog() and entry(): every key the store and the installed registry
// give an addon. `fromFile` is C++ only (not a property): true for an addon installed from a file or
// the custom folder rather than from the store index. MCP reports `custom` for those rows only.
struct AddonRow
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(bool unofficial MEMBER unofficial FINAL)
    Q_PROPERTY(bool system MEMBER system FINAL)
    Q_PROPERTY(bool custom MEMBER custom FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString description MEMBER description FINAL)
    Q_PROPERTY(QString details MEMBER details FINAL)
    Q_PROPERTY(QString author MEMBER author FINAL)
    Q_PROPERTY(QString license MEMBER license FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QStringList kinds MEMBER kinds FINAL)
    Q_PROPERTY(QString version MEMBER version FINAL)
    Q_PROPERTY(QString installedVersion MEMBER installedVersion FINAL)
    Q_PROPERTY(double downloadSize MEMBER downloadSize FINAL)
    Q_PROPERTY(double installedSize MEMBER installedSize FINAL)
    Q_PROPERTY(int items MEMBER items FINAL)
    Q_PROPERTY(QString state MEMBER state FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QString platform MEMBER platform FINAL)
    Q_PROPERTY(QString minAppVersion MEMBER minAppVersion FINAL)
    Q_PROPERTY(QStringList categories MEMBER categories FINAL)
    Q_PROPERTY(QString tagline MEMBER tagline FINAL)
    Q_PROPERTY(QString summary MEMBER summary FINAL)
    Q_PROPERTY(QStringList useCases MEMBER useCases FINAL)
    Q_PROPERTY(QStringList howTo MEMBER howTo FINAL)
    Q_PROPERTY(QList<AddonUnlock> unlocks MEMBER unlocks FINAL)
    Q_PROPERTY(QList<AddonRequirement> requires MEMBER requirements FINAL)
    Q_PROPERTY(QList<AddonRecommendation> recommends MEMBER recommends FINAL)
    Q_PROPERTY(QList<AddonImage> images MEMBER images FINAL)
    Q_PROPERTY(QString icon MEMBER icon FINAL)
    Q_PROPERTY(QString accent MEMBER accent FINAL)
    Q_PROPERTY(QStringList keywords MEMBER keywords FINAL)
    Q_PROPERTY(QList<AddonLink> links MEMBER links FINAL)
    Q_PROPERTY(QString family MEMBER family FINAL)
    Q_PROPERTY(int order MEMBER order FINAL)
public:
    QString id;
    bool unofficial = false;
    bool system = false;
    bool custom = false;
    QString name;
    QString description;
    QString details;
    QString author;
    QString license;
    QString kind;
    QStringList kinds;
    QString version;
    QString installedVersion;
    double downloadSize = 0;
    double installedSize = 0;
    int items = 0;
    QString state;
    QString error;
    QString platform;
    QString minAppVersion;
    QStringList categories;
    QString tagline;
    QString summary;
    QStringList useCases;
    QStringList howTo;
    QList<AddonUnlock> unlocks;
    QList<AddonRequirement> requirements;
    QList<AddonRecommendation> recommends;
    QList<AddonImage> images;
    QString icon;
    QString accent;
    QStringList keywords;
    QList<AddonLink> links;
    QString family;
    int order = 0;
    bool fromFile = false;
    bool operator==(const AddonRow &) const = default;
};

// A store category (catalog `categories`). subtitle and icon are empty when the catalog gives none.
struct AddonCategory
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString title MEMBER title FINAL)
    Q_PROPERTY(QString subtitle MEMBER subtitle FINAL)
    Q_PROPERTY(QString icon MEMBER icon FINAL)
    Q_PROPERTY(int order MEMBER order FINAL)
public:
    QString id;
    QString title;
    QString subtitle;
    QString icon;
    int order = 0;
    bool operator==(const AddonCategory &) const = default;
};

// A store shelf (catalog `collections`): addon ids in shelf order.
struct AddonCollection
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString title MEMBER title FINAL)
    Q_PROPERTY(QStringList addons MEMBER addons FINAL)
public:
    QString id;
    QString title;
    QStringList addons;
    bool operator==(const AddonCollection &) const = default;
};

struct AddonQueue
{
    Q_GADGET
    Q_PROPERTY(QStringList ids MEMBER ids FINAL)
    Q_PROPERTY(int count MEMBER count FINAL)
    Q_PROPERTY(double downloadSize MEMBER downloadSize FINAL)
    Q_PROPERTY(bool active MEMBER active FINAL)
public:
    QStringList ids;
    int count = 0;
    double downloadSize = 0;
    bool active = false;
    bool operator==(const AddonQueue &) const = default;
};

struct AddonPlanAdded
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString reason MEMBER reason FINAL)
    Q_PROPERTY(QString forName MEMBER forName FINAL)
public:
    QString id;
    QString name;
    QString reason;
    QString forName;
    bool operator==(const AddonPlanAdded &) const = default;
};

struct AddonPlanMissing
{
    Q_GADGET
    Q_PROPERTY(QString forId MEMBER forId FINAL)
    Q_PROPERTY(QString forName MEMBER forName FINAL)
    Q_PROPERTY(QString requirement MEMBER requirement FINAL)
public:
    QString forId;
    QString forName;
    QString requirement;
    bool operator==(const AddonPlanMissing &) const = default;
};

struct AddonPlan
{
    Q_GADGET
    Q_PROPERTY(QStringList ids MEMBER ids FINAL)
    Q_PROPERTY(QList<AddonPlanAdded> added MEMBER added FINAL)
    Q_PROPERTY(QList<AddonPlanMissing> missing MEMBER missing FINAL)
    Q_PROPERTY(double downloadSize MEMBER downloadSize FINAL)
    Q_PROPERTY(int count MEMBER count FINAL)
public:
    QStringList ids;
    QList<AddonPlanAdded> added;
    QList<AddonPlanMissing> missing;
    double downloadSize = 0;
    int count = 0;
    bool operator==(const AddonPlan &) const = default;
};

struct AddonEssential
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString version MEMBER version FINAL)
    Q_PROPERTY(QString description MEMBER description FINAL)
    Q_PROPERTY(double downloadSize MEMBER downloadSize FINAL)
public:
    QString id;
    QString name;
    QString version;
    QString description;
    double downloadSize = 0;
    bool operator==(const AddonEssential &) const = default;
};

struct AddonQuickSetup
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString description MEMBER description FINAL)
    Q_PROPERTY(double sizeBytes MEMBER sizeBytes FINAL)
    Q_PROPERTY(QString state MEMBER state FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(bool installed MEMBER installed FINAL)
    Q_PROPERTY(bool required MEMBER required FINAL)
public:
    QString id;
    QString name;
    QString description;
    double sizeBytes = 0;
    QString state;
    QString error;
    bool installed = false;
    bool required = false;
    bool operator==(const AddonQuickSetup &) const = default;
};

struct AddonUpdate
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString version MEMBER version FINAL)
    Q_PROPERTY(QString installedVersion MEMBER installedVersion FINAL)
    Q_PROPERTY(double downloadSize MEMBER downloadSize FINAL)
public:
    QString id;
    QString name;
    QString version;
    QString installedVersion;
    double downloadSize = 0;
    bool operator==(const AddonUpdate &) const = default;
};

struct AddonAcceleration
{
    Q_GADGET
    Q_PROPERTY(QString value MEMBER value FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(bool available MEMBER available FINAL)
public:
    QString value;
    QString label;
    bool available = false;
    bool operator==(const AddonAcceleration &) const = default;
};

struct AddonCustomEffect
{
    Q_GADGET
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QString folder MEMBER folder FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString description MEMBER description FINAL)
    Q_PROPERTY(QString category MEMBER category FINAL)
    Q_PROPERTY(QString thumbnail MEMBER thumbnail FINAL)
public:
    QString kind;
    QString folder;
    QString name;
    QString description;
    QString category;
    QString thumbnail;
    bool operator==(const AddonCustomEffect &) const = default;
};

// What a file reads as before it is installed. Only `error` is set when the file was refused.
struct AddonFileInfo
{
    Q_GADGET
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(QString type MEMBER type FINAL)
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString folder MEMBER folder FINAL)
    Q_PROPERTY(QString name MEMBER name FINAL)
    Q_PROPERTY(QString kind MEMBER kind FINAL)
    Q_PROPERTY(QString version MEMBER version FINAL)
    Q_PROPERTY(QString author MEMBER author FINAL)
    Q_PROPERTY(QString description MEMBER description FINAL)
    Q_PROPERTY(bool nativeCode MEMBER nativeCode FINAL)
    Q_PROPERTY(QString replaces MEMBER replaces FINAL)
public:
    QString error;
    QString type;
    QString id;
    QString folder;
    QString name;
    QString kind;
    QString version;
    QString author;
    QString description;
    bool nativeCode = false;
    QString replaces;
    bool operator==(const AddonFileInfo &) const = default;
};

// Downloads and installs addons. Lives in the app layer, not driftengine, so tools/ and tests/
// keep working with no network stack — they read the registry (drift::addon::AddonRegistry) and
// never write it.
//
// The remote index is the source of truth for what exists and at which version; installed.json is
// the source of truth for what is here. A row's state is derived by comparing the two.
class AddonManager : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QList<AddonRow> catalog READ catalog NOTIFY catalogChanged FINAL)
    // Store metadata. `categories` is the catalog's list in order, plus {id:"other", title:"Other"}
    // when some row has no catalog entry; `collections` keeps only addon ids that have a row.
    Q_PROPERTY(QList<AddonCategory> categories READ categories NOTIFY catalogChanged FINAL)
    Q_PROPERTY(QList<AddonCollection> collections READ collections NOTIFY catalogChanged FINAL)
    // {ids, count, downloadSize, active}: everything pending or running, in install order.
    Q_PROPERTY(AddonQueue queue READ queue NOTIFY queueChanged FINAL)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged FINAL)
    // Bumped with every kindChanged, for bindings on hasKind(), runtimeAvailable() and the catalogs
    // an addon fills.
    Q_PROPERTY(int kindRevision READ kindRevision NOTIFY kindRevisionChanged FINAL)
    Q_PROPERTY(bool refreshing READ refreshing NOTIFY refreshingChanged FINAL)
    // Header attention nudge: offer the core video / transitions / audio packs when they are not
    // yet installed as addons (bundled copies still work; installing unlocks the update channel).
    Q_PROPERTY(bool remindEssential READ remindEssential WRITE setRemindEssential
                   NOTIFY remindEssentialChanged FINAL)
    // Header attention nudge: mention installed packs that have a newer version on the store.
    Q_PROPERTY(bool remindUpdates READ remindUpdates WRITE setRemindUpdates
                   NOTIFY remindUpdatesChanged FINAL)

public:
    explicit AddonManager(QObject *parent = nullptr);
    ~AddonManager() override;

    // One row per known addon: id, name, description, details, author, license, kind, version,
    // installedVersion, downloadSize, installedSize, items, state.
    // state is one of: available, queued, downloading, installing, installed, update-available,
    // failed, needs-newer-app (minAppVersion is above this build; also sets minAppVersion on the
    // row). Store fields from the catalog: categories, tagline, summary, useCases, howTo, unlocks,
    // requires [{id, name, installed, reason, kind?}], recommends [{id, name, reason, installed}],
    // images [{src, caption, width, height}] with absolute URLs, icon, accent, keywords, links,
    // family, order. Entries marked hidden produce no row. system is true for an addon read from
    // the read-only system root (drift::addon::systemAddonsDir()), which cannot be removed.
    QList<AddonRow> catalog() const;
    QList<AddonCategory> categories() const;
    QList<AddonCollection> collections() const;
    AddonQueue queue() const;
    QString status() const;
    bool refreshing() const;

    bool remindEssential() const;
    void setRemindEssential(bool remind);
    bool remindUpdates() const;
    void setRemindUpdates(bool remind);

    // Uses the on-disk copy of the index when it is younger than six hours unless forced, so
    // launching offline is quiet rather than an error.
    Q_INVOKABLE void refresh(bool force = false);

    // install() is installMany({id}). Dependencies the catalog names are queued ahead of the
    // addon; installed and already-running ids are skipped, update-available ones are queued.
    Q_INVOKABLE void install(const QString &id);
    Q_INVOKABLE void installMany(const QStringList &ids);
    // What installMany(ids) would do: {ids (install order), added [{id, name, reason, forName}],
    // missing [{forId, forName, requirement}], downloadSize, count}.
    Q_INVOKABLE AddonPlan planInstall(const QStringList &ids) const;
    // The catalog() row for this id, or a row with an empty id.
    Q_INVOKABLE AddonRow entry(const QString &id) const;
    Q_INVOKABLE void cancel(const QString &id);
    // Refuses a system addon, saying so in status.
    Q_INVOKABLE void uninstall(const QString &id);
    // Whether an install or a download is under way, so files under addonsDir() are being written.
    bool writingFiles() const { return m_addonFileBusy || queue().count > 0; }

    // True when an addon providing this kind is installed — drives the empty states in
    // FontPicker, the stickers tab and subtitle generation.
    int kindRevision() const { return m_kindRevision; }
    Q_INVOKABLE bool hasKind(const QString &kind) const;
    Q_INVOKABLE QString firstAddonForKind(const QString &kind) const;

    // Essential packs (effects / transitions / audio) that exist on the store but are not in
    // installed.json. Empty when the index has not been loaded or every essential is present.
    Q_INVOKABLE QList<AddonEssential> missingEssentialAddons() const;
    // First-run Quick Setup list, in display order: {id, name, description, sizeBytes, state,
    // error, installed, required}. Ids missing from the loaded catalog still appear, with the
    // installed state read from the registry. state/error are the catalog() values.
    Q_INVOKABLE QList<AddonQuickSetup> quickSetupAddons() const;
    // Installed packs with a newer version on the store.
    Q_INVOKABLE QList<AddonUpdate> updatableAddons() const;

    // --- User packages (.driftfx from Drift Forge) ---------------------------------------
    // Copies the picked file (a content:// URI on Android) into the cache and reads its manifest.
    // Returns name, kind ("effects" | "transitions"), version, author and description, or a map
    // with only `error`. Nothing is installed until installUserPackage(), which acts on the file
    // inspected last and answers on userPackageInstalled.
    Q_INVOKABLE AddonFileInfo inspectUserPackage(const QUrl &url);
    // Sniffs the magic, since a content:// URI from "Open with" rarely carries the file name.
    Q_INVOKABLE bool isUserPackage(const QUrl &url) const;
    Q_INVOKABLE void installUserPackage();
    // Installs a .driftfx already on disk without asking, for packages the marketplace verified.
    // Blocking, and independent of inspectUserPackage(), so concurrent installs cannot race on
    // "the last inspected file". Returns an error message, empty on success.
    QString installUserPackageFile(const QString &path);
    // --- Addons from a file (.driftpkg, .zip, or a .driftfx routed to the above) ------------
    // Reads what the file claims to be and refuses it if this build cannot use it. Returns type
    // ("driftpkg" | "zip" | "driftfx"), name, version, author, description, nativeCode and
    // replaces (the name of an installed addon or store pack with the same id), or only `error`.
    // A "driftfx" result has gone through inspectUserPackage() and follows that flow instead; so
    // does a zip from Drift Forge (one folder with effect.json, transition.json, animation.json or
    // audio-effect.json and no manifest.json).
    Q_INVOKABLE AddonFileInfo inspectAddonFile(const QUrl &url);
    // Installs the file inspected last. An officially signed .driftpkg installs straight away;
    // anything else emits addonFileNeedsConfirmation() until called again with acceptUnverified.
    // Answers on userPackageInstalled.
    Q_INVOKABLE void installAddonFile(bool acceptUnverified);
    Q_INVOKABLE void discardAddonFile();
    // customAddonsDir(), created if missing so the file manager has something to open.
    Q_INVOKABLE QUrl customAddonsFolderUrl() const;
    // --- Custom effects: package folders under <AppData>/effects, transitions, audio-effects ---
    // One map per folder holding its manifest: kind, folder, name, description, category and
    // thumbnail (a file url, or "").
    Q_INVOKABLE QList<AddonCustomEffect> customEffects() const;
    // Deletes <AppData>/<kind>/<folder> and reloads that catalog.
    Q_INVOKABLE bool removeCustomEffect(const QString &kind, const QString &folder);
    Q_INVOKABLE QUrl customEffectsFolderUrl(const QString &kind) const;
    // Rescans all three, for folders the user changed by hand.
    Q_INVOKABLE void reloadCustomEffects();
    // Picks up folders added to or removed from the custom directory since the last look.
    Q_INVOKABLE void rescanCustomAddons();

    // Reload the catalogs behind these addon kinds and emit kindChanged for each, which is what
    // refreshes the browsers. Also used by MCP after it writes a package straight to disk.
    void reloadForKinds(const QStringList &kinds);

    // --- Acceleration ------------------------------------------------------------------
    // Whether an ONNX Runtime is installed at all. Every AI feature needs one, so this gates
    // their empty states alongside the model each of them wants.
    Q_INVOKABLE bool runtimeAvailable() const;

    // One row per selectable option: value, label, available. Always contains "auto" and "cpu".
    Q_INVOKABLE QList<AddonAcceleration> accelerationOptions() const;
    Q_INVOKABLE QString acceleration() const;
    Q_INVOKABLE void setAcceleration(const QString &variant);
    // What stops the engine that would run AI right now from using the graphics card, when that
    // is something the user has to install or change (ROCm for AMD), or empty.
    Q_INVOKABLE QString accelerationProblem() const;

    // True once a runtime addon has been installed or removed in a session that had already
    // loaded one. The library is loaded once per process, so the change only takes effect on the
    // next launch and the dialog has to say so.
    Q_INVOKABLE bool runtimeRestartRequired() const;
    // accelerationOptions() narrowed to what works without a restart, minus `failed`: the
    // choices offered when an engine the user picked could not run a model.
    Q_INVOKABLE QList<AddonAcceleration> fallbackAccelerationOptions(const QString &failed) const;
    // The answer to accelerationFailed: the variant to switch to, or empty to give up.
    Q_INVOKABLE void answerAccelerationFailure(const QString &variant);

signals:
    void catalogChanged();
    void queueChanged();
    void statusChanged();
    void refreshingChanged();
    void remindEssentialChanged();
    void remindUpdatesChanged();
    // Emitted continuously during download and extraction; the dialog binds this rather than
    // rebuilding the whole catalogue list several times a second.
    void progressChanged(const QString &id, double fraction, const QString &phase);
    // A kind's content changed on disk and its catalog has already been reloaded.
    void kindChanged(const QString &kind);
    void kindRevisionChanged();
    // Per-transfer outcome. `status` is a mixed-purpose display string — it carries
    // store errors, per-transfer failures and the empty success state alike — so
    // these exist to let callers react to an outcome without reading its prose.
    void transferFailed(const QString &id, const QString &reason);
    void transferSucceeded(const QString &id);
    // Outcome of installUserPackage(); `error` is empty on success.
    void userPackageInstalled(const QString &name, const QString &error);
    // The file from inspectAddonFile() is not signed by the Drift team; the UI asks before
    // calling installAddonFile(true) or discardAddonFile().
    void addonFileNeedsConfirmation();
    // An explicitly chosen AI engine could not load a model. When `waiting`, the load is paused
    // on its own thread until answerAccelerationFailure() and is retried with the answer.
    void accelerationFailed(const QString &variant, const QString &error, bool waiting);

private:
    struct Transfer;

    void setStatus(const QString &status);
    void setRefreshing(bool refreshing);
    bool applyIndex(const QByteArray &json, bool fromCache);
    void startDownload(const QString &id);
    void finishDownload(const QString &id);
    void beginExtract(const QString &id, const QString &packagePath);
    void failTransfer(const QString &id, const QString &message);
    enum class Outcome { Succeeded, Failed, Cancelled };
    // Frees the id's place in the queue: dependents still waiting for a failed or cancelled id are
    // dropped, then the next item starts.
    void settle(const QString &id, Outcome outcome);
    void pump();
    void queueExtract(const QString &id);
    void startNextExtract();
    void loadCatalog();
    void fetchCatalog(bool force);
    bool applyCatalog(const QByteArray &json);
    AddonCatalog::Plan planFor(const QStringList &ids) const;
    QString addonName(const QString &id) const;
    QList<AddonCatalog::IndexRow> indexRows() const;
    bool pendingId(const QString &id) const;
    void sweepDownloadCache();
    QString askForOtherAcceleration(const QString &failed, const QString &error);

    QString m_status;
    bool m_refreshing = false;
    QList<RemoteAddon> m_remote;
    AddonCatalog m_catalog;
    bool m_catalogFetching = false;
    // Ids waiting for a download slot, in install order, and what each must wait for.
    QStringList m_queue;
    QHash<QString, QStringList> m_needs;
    // Downloaded and waiting for the one extraction at a time.
    QStringList m_extractWaiting;
    QString m_extractingId;
    QHash<QString, std::shared_ptr<Transfer>> m_transfers;
    QHash<QString, QString> m_failures;
    // Download links expire after an hour, so an install started from a stale cached index gets
    // rejected. Those ids are re-driven once a fresh index lands; the set stops a rejected-twice
    // addon looping forever.
    QStringList m_awaitingFreshIndex;
    QSet<QString> m_retried;
    bool m_runtimeRestartRequired = false;
    QMutex m_askMutex;
    QWaitCondition m_askAnswered;
    std::optional<QString> m_askAnswer;
    bool m_quitting = false;
    QString m_userPackagePath;
    // Set when m_userPackagePath is a zip exported by Drift Forge rather than a .driftfx:
    // the top folder holding the manifest, its catalog kind and display name.
    QString m_userPackageZipFolder;
    QString m_userPackageZipKind;
    QString m_userPackageZipName;
    QString m_addonFilePath;
    QString m_addonFileType; // "driftpkg" | "zip"
    // Inside the zip: "" or "<top folder>/", whichever holds manifest.json.
    QString m_addonFileZipPrefix;
    QString m_addonFileId;
    QString m_addonFileName;
    // False when m_addonFilePath is the user's own file rather than a copy in the cache.
    bool m_addonFileOwned = false;
    int m_kindRevision = 0;
    bool m_addonFileBusy = false;
    QNetworkAccessManager *m_network = nullptr;
};
