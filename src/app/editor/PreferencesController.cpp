#include "app/editor/PreferencesController.h"
#include "app/GraphicsApiChoice.h"
#include "core/base/CacheRoot.h"
#include "engine/capture/RecordingLocation.h"
#include "engine/encode/proxies/ProxyLocation.h"
#include "engine/encode/proxies/ProxyNaming.h"
#include "engine/encode/proxies/ReverseProxyCache.h"
#include "engine/EngineTuning.h"

#include "engine/gpu/device/GpuPreference.h"
#include "engine/decode/hw/HwAccel.h"
#include "engine/decode/hw/VaapiZeroCopy.h"
#include "engine/platform/AndroidUri.h"
#include "core/edit/TimelineOps.h"

#include <QCoreApplication>
#include <QDir>
#include <QPointer>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QLibraryInfo>
#include <QLocale>
#include <QNetworkProxy>
#include <QNetworkProxyFactory>
#if !defined(Q_OS_WASM)
#include <QProcess>
#endif
#include <QScreen>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QTranslator>
#include <QUrl>
#include <QVariantMap>
#include <QtConcurrent>

#ifdef Q_OS_ANDROID
#include <QJniEnvironment>
#include <QJniObject>
#endif

#include <cmath>
#include <limits>

namespace {

QTranslator g_appTranslator;
QTranslator g_qtTranslator;
QString g_appliedShell;

// 0 means automatic; anything else is at least the 128 MiB floor.
int normalizedFrameCacheMiB(int mib)
{
    return mib <= 0 ? 0 : qBound(128, mib, 8192);
}
// QT_SCALE_FACTOR came from ui/scale rather than the user's environment.
bool g_uiScaleFromSettings = false;
// The OS display scale ui/scale is measured against. 1.0 leaves ui/scale relative to the OS
// scale; Windows passes its own, which makes ui/scale the absolute size.
double g_osDisplayScale = 1.0;

QString storedUiLanguage()
{
    return QSettings().value(QStringLiteral("ui/language")).toString().trimmed();
}

bool storedUiLanguageChosen()
{
    return QSettings().value(QStringLiteral("ui/languageChosen"), false).toBool();
}

// True when this install has already been used as an editor, so a newly added first-launch
// language prompt must not appear for people who upgraded. Window geometry is written on the
// first show, so it is not a signal — last session / recents / an explicit language are.
bool looksLikeReturningInstall()
{
    QSettings settings;
    if (settings.contains(QStringLiteral("ui/language")))
        return true;
    if (!settings.value(QStringLiteral("lastSessionPath")).toString().isEmpty())
        return true;
    if (!settings.value(QStringLiteral("recentProjects")).toStringList().isEmpty())
        return true;
    return false;
}

bool needsFirstLaunchLanguagePrompt()
{
    if (storedUiLanguageChosen())
        return false;
    return !looksLikeReturningInstall();
}

void markUiLanguageChosen()
{
    QSettings().setValue(QStringLiteral("ui/languageChosen"), true);
}

// Settings that describe this machine or hold a credential or trust grant. Matched on the last
// path segment, so cloud/<provider>/apiKey and market/accessToken are caught without a list per
// provider. ui/layout/<panel> is matched by prefix: panel geometry is tied to the display.
bool isMachineOrSecretSetting(const QString &key)
{
    static const QSet<QString> kLeaves = {
        QStringLiteral("accessToken"), QStringLiteral("refreshToken"), QStringLiteral("expiresAt"),
        QStringLiteral("accountId"), QStringLiteral("accountName"), QStringLiteral("coins"),
        QStringLiteral("apiKey"), QStringLiteral("token"), QStringLiteral("consent"),
        QStringLiteral("consented"), QStringLiteral("trusted"),
        QStringLiteral("geometry"), QStringLiteral("maximized"), QStringLiteral("lastSessionPath"),
        QStringLiteral("recentProjects"), QStringLiteral("lastFolder"), QStringLiteral("lastDownloadDir"),
        QStringLiteral("lastCheck"), QStringLiteral("announcedVersion"), QStringLiteral("skippedVersion"),
        QStringLiteral("pendingVersion"), QStringLiteral("pendingUrl"), QStringLiteral("pendingAssetUrl"),
        QStringLiteral("pendingAssetName"), QStringLiteral("pendingAssetSha256"),
        QStringLiteral("pendingAssetSize"), QStringLiteral("pendingNotes"),
        QStringLiteral("variant"), QStringLiteral("outputDeviceId"), QStringLiteral("decodeMode"),
        QStringLiteral("hardwareDecode"), QStringLiteral("vaapiZeroCopy"), QStringLiteral("d3d11ZeroCopy"),
        QStringLiteral("mediaCodecZeroCopy"), QStringLiteral("preferredGpu"),
        QStringLiteral("graphicsApi"), QStringLiteral("graphicsApiPending"),
        QStringLiteral("graphicsApiRevertedFrom"),
        QStringLiteral("speedFactor"), QStringLiteral("speedCalibrated"),
        QStringLiteral("proxyPassword"),
    };
    return key.startsWith(QLatin1String("ui/layout/"))
           || kLeaves.contains(key.section(QLatin1Char('/'), -1));
}

void applyNetworkProxy(const QString &mode, const QString &host, int port, const QString &user,
                       const QString &password)
{
    if ((mode == QLatin1String("http") || mode == QLatin1String("socks5")) && !host.isEmpty()) {
        const auto type = mode == QLatin1String("http") ? QNetworkProxy::HttpProxy
                                                        : QNetworkProxy::Socks5Proxy;
        QNetworkProxy::setApplicationProxy(QNetworkProxy(type, host, port, user, password));
    } else if (mode == QLatin1String("none")) {
        QNetworkProxy::setApplicationProxy(QNetworkProxy(QNetworkProxy::NoProxy));
    } else {
        QNetworkProxyFactory::setUseSystemConfiguration(true);
        QNetworkProxy::setApplicationProxy(QNetworkProxy(QNetworkProxy::DefaultProxy));
    }
}

double normalizeUiScale(double scale)
{
    if (scale <= 0.0)
        return 0.0;
    static const double kSteps[] = {0.75, 0.8, 0.9, 1.0, 1.25, 1.5, 1.75, 2.0};
    double best = 1.0;
    double bestDist = std::numeric_limits<double>::max();
    for (double step : kSteps) {
        const double dist = std::abs(scale - step);
        if (dist < bestDist) {
            best = step;
            bestDist = dist;
        }
    }
    return best;
}

double appliedUiScaleFromEnvironment()
{
    bool ok = false;
    const double env = qEnvironmentVariable("QT_SCALE_FACTOR").toDouble(&ok);
    if (ok && env > 0.0)
        return env * g_osDisplayScale;
    return g_osDisplayScale;
}

QLocale uiLocaleFromStored()
{
    const QString code = storedUiLanguage();
    return code.isEmpty() ? QLocale::system() : QLocale(code);
}

QString languageLabel(const QString &code)
{
    const QLocale loc(code);
    QString native = loc.nativeLanguageName();
    if (native.isEmpty())
        return code;
    if (code.contains(QLatin1Char('_')) || code.contains(QLatin1Char('-'))) {
        const QString territory = loc.nativeTerritoryName();
        if (!territory.isEmpty())
            native += QStringLiteral(" (%1)").arg(territory);
    }
    return native;
}

int normalizedAutosaveInterval(int seconds)
{
    return seconds == 0 || seconds == 15 || seconds == 30 || seconds == 60 || seconds == 300
        ? seconds
        : 15;
}

// Owned by a live QNetworkDiskCache or an update download; deleting them breaks their owner.
bool isLiveCacheFolder(const QString &name)
{
    return name == QLatin1String("qml-http") || name == QLatin1String("marketplace")
        || name == QLatin1String("updates");
}

qint64 cacheFolderSize(const QString &root)
{
    qint64 total = 0;
    const QFileInfoList entries = QDir(root).entryInfoList(
        QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot | QDir::NoSymLinks);
    for (const QFileInfo &entry : entries) {
        if (isLiveCacheFolder(entry.fileName()))
            continue;
        if (!entry.isDir()) {
            total += entry.size();
            continue;
        }
        QDirIterator it(entry.absoluteFilePath(), QDir::Files | QDir::Hidden | QDir::NoSymLinks,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            total += it.fileInfo().size();
        }
    }
    return total;
}

void clearCacheFolder(const QString &root)
{
    const QFileInfoList entries = QDir(root).entryInfoList(
        QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot | QDir::NoSymLinks);
    for (const QFileInfo &entry : entries) {
        if (isLiveCacheFolder(entry.fileName()))
            continue;
        if (entry.isDir())
            QDir(entry.absoluteFilePath()).removeRecursively();
        else
            QFile::remove(entry.absoluteFilePath());
    }
}
} // namespace

namespace {
const QStringList kWhatYouMake = {QString(), QStringLiteral("youtube"), QStringLiteral("shorts"),
                                  QStringLiteral("films"), QStringLiteral("podcasts"),
                                  QStringLiteral("tutorials")};
const QStringList kExperienceLevels = {QStringLiteral("first"), QStringLiteral("some"), QStringLiteral("pro")};
const QStringList kAgenticLevels = {QStringLiteral("none"), QStringLiteral("some"), QStringLiteral("lots")};
const QStringList kAgenticWorkspaceIds = {QStringLiteral("ai"), QStringLiteral("procedural")};
} // namespace

QStringList PreferencesController::studioWorkspaceIds()
{
    return {QStringLiteral("3d"), QStringLiteral("procedural"), QStringLiteral("forge"),
            QStringLiteral("audio-forge"), QStringLiteral("ai")};
}

PreferencesController::PreferencesController(QObject *parent)
    : QObject(parent)
{
    QSettings settings;
    m_reopenLastProject = settings.value(QStringLiteral("editor/reopenLastProject"), false).toBool();
    m_commandBarEnabled = settings.value(QStringLiteral("commandBar/enabled"), true).toBool();
    m_showRailLabels = settings.value(QStringLiteral("ui/railLabels"), true).toBool();
    m_showTips = settings.value(QStringLiteral("ui/showTips"), true).toBool();
    m_whatYouMake = settings.value(QStringLiteral("personalize/whatYouMake")).toString();
    if (!kWhatYouMake.contains(m_whatYouMake))
        m_whatYouMake.clear();
    m_experienceLevel = settings.value(QStringLiteral("personalize/experienceLevel"), m_experienceLevel).toString();
    if (!kExperienceLevels.contains(m_experienceLevel))
        m_experienceLevel = QStringLiteral("some");
    m_agenticUse = settings.value(QStringLiteral("personalize/agenticUse"), m_agenticUse).toString();
    if (!kAgenticLevels.contains(m_agenticUse))
        m_agenticUse = QStringLiteral("some");
    m_hiddenWorkspaces = settings.value(QStringLiteral("ui/hiddenWorkspaces")).toStringList();
    m_hiddenWorkspaces.removeAll(QStringLiteral("edit"));
    m_agentNotifications = settings.value(QStringLiteral("agent/notifications"), QStringLiteral("problems")).toString();
    if (!agentNotificationLevels().contains(m_agentNotifications))
        m_agentNotifications = QStringLiteral("problems");
    m_proxySuggestion = settings.value(QStringLiteral("proxy/suggestion"), QStringLiteral("ask")).toString();
    if (!proxySuggestionModes().contains(m_proxySuggestion))
        m_proxySuggestion = QStringLiteral("ask");
    m_proxyFolder = settings.value(QStringLiteral("proxy/folder")).toString();
    m_proxyLocation = settings.value(QStringLiteral("proxy/location"), QStringLiteral("beside")).toString();
    // An unknown value reads as beside; "folder" needs a folder and a platform that can have one.
    if (!drift::proxyLocationFromString(m_proxyLocation)
        || (m_proxyLocation == QLatin1String("folder") && (m_proxyFolder.isEmpty() || !proxyFolderSupported())))
        m_proxyLocation = QStringLiteral("beside");
    m_recordingFolder = settings.value(QStringLiteral("capture/folder")).toString();
    m_recordingLocation =
        settings.value(QStringLiteral("capture/location"), QStringLiteral("movies")).toString();
    // An unknown value reads as the Movies folder; "folder" needs a folder to have been chosen.
    // "project" is allowed with no project open — chooseRecordingTarget falls back and says so,
    // which is better than silently rewriting the user's choice behind their back.
    if (!drift::recordingLocationFromString(m_recordingLocation)
        || (m_recordingLocation == QLatin1String("folder") && m_recordingFolder.isEmpty()))
        m_recordingLocation = QStringLiteral("movies");
    m_undoHistoryMode = settings.value(QStringLiteral("editor/undoHistoryMode"), QStringLiteral("session")).toString();
    if (!undoHistoryModes().contains(m_undoHistoryMode))
        m_undoHistoryMode = QStringLiteral("session");
    m_undoHistoryLimit = qMax(0, settings.value(QStringLiteral("editor/undoHistoryLimit"), 200).toInt());
    m_timelineOverviewVisible =
        settings.value(QStringLiteral("ui/timelineOverviewVisible"), false).toBool();
    m_keyframeStripVisible =
        settings.value(QStringLiteral("ui/keyframeStripVisible"), true).toBool();
    m_audioMixerVisible =
        settings.value(QStringLiteral("ui/audioMixerVisible"), false).toBool();
    m_audioMixerWidth = settings.value(QStringLiteral("ui/audioMixerWidth"), 0.0).toDouble();
    if (m_audioMixerWidth > 0)
        m_audioMixerWidth = qBound(160.0, m_audioMixerWidth, 2000.0);
    m_trackLabelsWidth = qBound(64.0,
        settings.value(QStringLiteral("ui/trackLabelsWidth"), 170.0).toDouble(), 360.0);
    m_androidTrackLabelsWidth = qBound(56.0,
        settings.value(QStringLiteral("ui/androidTrackLabelsWidth"), 68.0).toDouble(), 200.0);
    m_timelineToolbarItems = settings.value(QStringLiteral("ui/timelineToolbarItems")).toStringList();
    m_timelineMenuItems = settings.value(QStringLiteral("ui/timelineMenuItems")).toStringList();
    m_proxyNamePatterns = settings.contains(QStringLiteral("proxy/namePatterns"))
        ? settings.value(QStringLiteral("proxy/namePatterns")).toStringList()
        : drift::defaultProxyNamePatterns();
    // Checked means "allowed", not "forced": with the key unset the engine is in Auto and
    // will use zero-copy on drivers it has been verified against, so showing the box
    // unchecked would contradict what the preview is actually doing. Unchecking writes an
    // explicit false, which turns it off everywhere.
#if defined(Q_OS_WIN)
    // Same switch, Windows' import: on by default, so checked unless explicitly turned off.
    m_vaapiZeroCopy = drift::d3d11ZeroCopyEnabled();
#else
    m_vaapiZeroCopy = drift::vaapiZeroCopyMode() != drift::VaapiZeroCopyMode::Off;
#endif
    m_preferredGpu = drift::gpu::preferenceId(drift::gpu::storedPreference());
    m_uiGraphicsApi = drift::graphics::storedApi();
    m_mediaCodecZeroCopy =
        settings.value(QStringLiteral("preview/mediaCodecZeroCopy"), false).toBool();
    m_invertTimelineScroll = settings.value(QStringLiteral("timeline/invertScroll"), false).toBool();
    m_autoCrossfadeOverlaps = settings.value(QStringLiteral("timeline/autoCrossfadeOverlaps"), true).toBool();
    m_autoSelectUnderPlayhead = settings.value(QStringLiteral("timeline/autoSelectUnderPlayhead"), false).toBool();
    m_networkProxyMode = settings.value(QStringLiteral("network/proxyMode"), QStringLiteral("system")).toString();
    m_networkProxyHost = settings.value(QStringLiteral("network/proxyHost")).toString();
    m_networkProxyPort = settings.value(QStringLiteral("network/proxyPort")).toInt();
    m_networkProxyUser = settings.value(QStringLiteral("network/proxyUser")).toString();
    m_networkProxyPassword = settings.value(QStringLiteral("network/proxyPassword")).toString();
    m_autosaveIntervalSeconds =
        normalizedAutosaveInterval(settings.value(QStringLiteral("editor/autosaveIntervalSeconds"), 15).toInt());
    m_stillDurationSeconds = qBound(0.5,
        settings.value(QStringLiteral("timeline/stillDurationSeconds"), 5.0).toDouble(), 60.0);
    drift::setImageClipDurationUs(drift::secondsToUs(m_stillDurationSeconds));
    loadPerformanceSettings();
    m_transitionDurationSeconds = qBound(0.1,
        settings.value(QStringLiteral("timeline/transitionDurationSeconds"), 1.0).toDouble(), 5.0);
    m_recentTransitions = settings.value(QStringLiteral("timeline/recentTransitions")).toStringList();
    m_recentTitleTemplates = settings.value(QStringLiteral("text/recentTitleTemplates")).toStringList();
    m_recentFonts = settings.value(QStringLiteral("text/recentFonts")).toStringList();
    applyNetworkProxy(m_networkProxyMode, m_networkProxyHost, m_networkProxyPort, m_networkProxyUser,
                      m_networkProxyPassword);
    m_uiLanguage = storedUiLanguage();
    m_needsUiLanguagePrompt = needsFirstLaunchLanguagePrompt();
    m_uiScale = storedUiScale();
    m_interfaceShell = storedInterfaceShell();
    // Unset means the user has never toggled the theme, so the UI keeps tracking the OS.
    const QVariant storedDarkMode = settings.value(QStringLiteral("ui/darkMode"));
    m_darkModeOverridden = storedDarkMode.isValid();
    m_darkModePreferred = storedDarkMode.toBool();
    // Likewise unset means the workspace still follows the canvas orientation.
    const QVariant storedWorkspace = settings.value(QStringLiteral("ui/workspaceLayout"));
    m_workspaceLayoutOverridden = storedWorkspace.isValid();
    if (m_workspaceLayoutOverridden) {
        m_workspaceLayoutPreferred = storedWorkspace.toString() == QStringLiteral("portrait")
            ? QStringLiteral("portrait")
            : QStringLiteral("landscape");
    }
}

void PreferencesController::setDarkModePreference(bool enabled)
{
    if (m_darkModeOverridden && m_darkModePreferred == enabled)
        return;
    m_darkModeOverridden = true;
    m_darkModePreferred = enabled;
    QSettings settings;
    settings.setValue(QStringLiteral("ui/darkMode"), m_darkModePreferred);
    emit darkModePreferenceChanged();
}

void PreferencesController::clearDarkModePreference()
{
    if (!m_darkModeOverridden)
        return;
    m_darkModeOverridden = false;
    QSettings settings;
    settings.remove(QStringLiteral("ui/darkMode"));
    emit darkModePreferenceChanged();
}

void PreferencesController::setWorkspaceLayoutPreference(const QString &layout)
{
    const QString normalized = layout == QStringLiteral("portrait")
        ? QStringLiteral("portrait")
        : QStringLiteral("landscape");
    if (m_workspaceLayoutOverridden && m_workspaceLayoutPreferred == normalized)
        return;
    m_workspaceLayoutOverridden = true;
    m_workspaceLayoutPreferred = normalized;
    QSettings settings;
    settings.setValue(QStringLiteral("ui/workspaceLayout"), m_workspaceLayoutPreferred);
    emit workspaceLayoutPreferenceChanged();
}

void PreferencesController::clearWorkspaceLayoutPreference()
{
    if (!m_workspaceLayoutOverridden)
        return;
    m_workspaceLayoutOverridden = false;
    QSettings settings;
    settings.remove(QStringLiteral("ui/workspaceLayout"));
    emit workspaceLayoutPreferenceChanged();
}

void PreferencesController::setTimelineOverviewVisible(bool visible)
{
    if (m_timelineOverviewVisible == visible)
        return;
    m_timelineOverviewVisible = visible;
    QSettings settings;
    settings.setValue(QStringLiteral("ui/timelineOverviewVisible"), m_timelineOverviewVisible);
    emit timelineOverviewVisibleChanged();
}

void PreferencesController::setKeyframeStripVisible(bool visible)
{
    if (m_keyframeStripVisible == visible)
        return;
    m_keyframeStripVisible = visible;
    QSettings settings;
    settings.setValue(QStringLiteral("ui/keyframeStripVisible"), m_keyframeStripVisible);
    emit keyframeStripVisibleChanged();
}

void PreferencesController::setAudioMixerVisible(bool visible)
{
    if (m_audioMixerVisible == visible)
        return;
    m_audioMixerVisible = visible;
    QSettings settings;
    settings.setValue(QStringLiteral("ui/audioMixerVisible"), m_audioMixerVisible);
    emit audioMixerVisibleChanged();
}

void PreferencesController::setAudioMixerWidth(qreal width)
{
    width = width > 0 ? qBound(160.0, qreal(qRound(width)), 2000.0) : 0.0;
    if (qFuzzyCompare(m_audioMixerWidth + 1, width + 1))
        return;
    m_audioMixerWidth = width;
    QSettings settings;
    settings.setValue(QStringLiteral("ui/audioMixerWidth"), m_audioMixerWidth);
    emit audioMixerWidthChanged();
}

void PreferencesController::setTrackLabelsWidth(qreal width)
{
    width = qBound(64.0, qreal(qRound(width)), 360.0);
    if (qFuzzyCompare(m_trackLabelsWidth, width))
        return;
    m_trackLabelsWidth = width;
    QSettings settings;
    settings.setValue(QStringLiteral("ui/trackLabelsWidth"), m_trackLabelsWidth);
    emit trackLabelsWidthChanged();
}

void PreferencesController::setAndroidTrackLabelsWidth(qreal width)
{
    width = qBound(56.0, qreal(qRound(width)), 200.0);
    if (qFuzzyCompare(m_androidTrackLabelsWidth, width))
        return;
    m_androidTrackLabelsWidth = width;
    QSettings settings;
    settings.setValue(QStringLiteral("ui/androidTrackLabelsWidth"), m_androidTrackLabelsWidth);
    emit androidTrackLabelsWidthChanged();
}

void PreferencesController::setProxyNamePatterns(const QStringList &patterns)
{
    QStringList clean;
    for (const QString &pattern : patterns) {
        if (drift::proxyRuleFromString(pattern) && !clean.contains(pattern))
            clean.append(pattern);
    }
    if (clean == m_proxyNamePatterns)
        return;
    m_proxyNamePatterns = clean;
    QSettings().setValue(QStringLiteral("proxy/namePatterns"), clean);
    emit proxyNamePatternsChanged();
}

void PreferencesController::addProxyNamePattern(const QString &pattern)
{
    if (m_proxyNamePatterns.contains(pattern))
        return;
    setProxyNamePatterns(m_proxyNamePatterns + QStringList{pattern});
}

void PreferencesController::resetProxyNamePatterns()
{
    const QStringList defaults = drift::defaultProxyNamePatterns();
    if (m_proxyNamePatterns == defaults)
        return;
    m_proxyNamePatterns = defaults;
    QSettings().remove(QStringLiteral("proxy/namePatterns"));
    emit proxyNamePatternsChanged();
}

void PreferencesController::setTimelineToolbarLayout(const QStringList &toolbarItems,
                                                     const QStringList &menuItems)
{
    if (m_timelineToolbarItems == toolbarItems && m_timelineMenuItems == menuItems)
        return;
    m_timelineToolbarItems = toolbarItems;
    m_timelineMenuItems = menuItems;
    QSettings settings;
    if (toolbarItems.isEmpty() && menuItems.isEmpty()) {
        settings.remove(QStringLiteral("ui/timelineToolbarItems"));
        settings.remove(QStringLiteral("ui/timelineMenuItems"));
    } else {
        settings.setValue(QStringLiteral("ui/timelineToolbarItems"), toolbarItems);
        settings.setValue(QStringLiteral("ui/timelineMenuItems"), menuItems);
    }
    emit timelineToolbarLayoutChanged();
}

void PreferencesController::setShowRailLabels(bool enabled)
{
    if (m_showRailLabels == enabled)
        return;
    m_showRailLabels = enabled;
    QSettings().setValue(QStringLiteral("ui/railLabels"), m_showRailLabels);
    emit showRailLabelsChanged();
}

bool PreferencesController::tipDismissed(const QString &id) const
{
    return QSettings().value(QStringLiteral("tips/") + id, false).toBool();
}

void PreferencesController::dismissTip(const QString &id)
{
    QSettings().setValue(QStringLiteral("tips/") + id, true);
}

void PreferencesController::resetDismissedTips()
{
    QSettings settings;
    settings.remove(QStringLiteral("tips"));
}

void PreferencesController::setShowTips(bool enabled)
{
    if (m_showTips == enabled)
        return;
    m_showTips = enabled;
    QSettings().setValue(QStringLiteral("ui/showTips"), m_showTips);
    emit showTipsChanged();
}

void PreferencesController::setWhatYouMake(const QString &value)
{
    if (!kWhatYouMake.contains(value) || m_whatYouMake == value)
        return;
    m_whatYouMake = value;
    QSettings().setValue(QStringLiteral("personalize/whatYouMake"), m_whatYouMake);
    emit whatYouMakeChanged();
}

void PreferencesController::setHiddenWorkspaces(const QStringList &ids)
{
    QStringList cleaned;
    for (const QString &id : ids) {
        if (id != QLatin1String("edit") && !cleaned.contains(id))
            cleaned.append(id);
    }
    if (cleaned == m_hiddenWorkspaces)
        return;
    m_hiddenWorkspaces = cleaned;
    QSettings().setValue(QStringLiteral("ui/hiddenWorkspaces"), m_hiddenWorkspaces);
    emit hiddenWorkspacesChanged();
}

void PreferencesController::setExperienceLevel(const QString &level)
{
    if (!kExperienceLevels.contains(level) || m_experienceLevel == level)
        return;
    m_experienceLevel = level;
    QSettings().setValue(QStringLiteral("personalize/experienceLevel"), m_experienceLevel);
    QStringList hidden = m_hiddenWorkspaces;
    for (const QString &id : studioWorkspaceIds()) {
        if (level == QLatin1String("first"))
            hidden.append(id);
        else if (!(m_agenticUse == QLatin1String("none") && kAgenticWorkspaceIds.contains(id)))
            hidden.removeAll(id);
    }
    emit experienceLevelChanged();
    setHiddenWorkspaces(hidden);
}

void PreferencesController::setAgenticUse(const QString &level)
{
    if (!kAgenticLevels.contains(level) || m_agenticUse == level)
        return;
    m_agenticUse = level;
    QSettings().setValue(QStringLiteral("personalize/agenticUse"), m_agenticUse);
    QStringList hidden = m_hiddenWorkspaces;
    for (const QString &id : kAgenticWorkspaceIds) {
        if (level == QLatin1String("none"))
            hidden.append(id);
        else if (m_experienceLevel != QLatin1String("first"))
            hidden.removeAll(id);
    }
    emit agenticUseChanged();
    setHiddenWorkspaces(hidden);
}

void PreferencesController::setCommandBarEnabled(bool enabled)
{
    if (m_commandBarEnabled == enabled)
        return;
    m_commandBarEnabled = enabled;
    QSettings().setValue(QStringLiteral("commandBar/enabled"), m_commandBarEnabled);
    emit commandBarEnabledChanged();
}

void PreferencesController::setReopenLastProject(bool enabled)
{
    if (m_reopenLastProject == enabled)
        return;
    m_reopenLastProject = enabled;
    QSettings settings;
    settings.setValue(QStringLiteral("editor/reopenLastProject"), m_reopenLastProject);
    emit reopenLastProjectChanged();
}

QStringList PreferencesController::agentNotificationLevels()
{
    return {QStringLiteral("all"), QStringLiteral("problems"), QStringLiteral("none")};
}

void PreferencesController::setAgentNotifications(const QString &level)
{
    if (!agentNotificationLevels().contains(level) || m_agentNotifications == level)
        return;
    m_agentNotifications = level;
    QSettings().setValue(QStringLiteral("agent/notifications"), m_agentNotifications);
    emit agentNotificationsChanged();
}

QStringList PreferencesController::proxySuggestionModes()
{
    return {QStringLiteral("ask"), QStringLiteral("always"), QStringLiteral("never")};
}

void PreferencesController::setProxySuggestion(const QString &mode)
{
    if (!proxySuggestionModes().contains(mode) || m_proxySuggestion == mode)
        return;
    m_proxySuggestion = mode;
    QSettings().setValue(QStringLiteral("proxy/suggestion"), m_proxySuggestion);
    emit proxySuggestionChanged();
}

bool PreferencesController::proxyFolderSupported()
{
#ifdef Q_OS_ANDROID
    return false;
#else
    return true;
#endif
}

void PreferencesController::setProxyLocation(const QString &location)
{
    const auto parsed = drift::proxyLocationFromString(location);
    if (!parsed || location == m_proxyLocation)
        return;
    if (*parsed == drift::ProxyLocation::Folder && (m_proxyFolder.isEmpty() || !proxyFolderSupported()))
        return;
    m_proxyLocation = location;
    QSettings().setValue(QStringLiteral("proxy/location"), m_proxyLocation);
    emit proxyLocationChanged();
}

void PreferencesController::setRecordingLocation(const QString &location)
{
    const auto parsed = drift::recordingLocationFromString(location);
    if (!parsed || location == m_recordingLocation)
        return;
    if (*parsed == drift::RecordingLocation::Folder && m_recordingFolder.isEmpty())
        return;
    m_recordingLocation = location;
    QSettings().setValue(QStringLiteral("capture/location"), m_recordingLocation);
    emit recordingLocationChanged();
}

QUrl PreferencesController::recordingFolderUrl() const
{
    return m_recordingFolder.isEmpty() ? QUrl() : QUrl::fromLocalFile(m_recordingFolder);
}

QString PreferencesController::setRecordingFolder(const QString &path)
{
    // The folder picker hands over a file:// URL; agents and the config hand over a path.
    const QString raw = path.trimmed().startsWith(QLatin1String("file:"), Qt::CaseInsensitive)
                            ? QUrl(path.trimmed()).toLocalFile()
                            : path.trimmed();
    const QString clean = QDir::cleanPath(raw);
    if (raw.isEmpty() || !QDir::isAbsolutePath(clean))
        return tr("Choose a folder by its full path.");
    if (!QFileInfo(clean).isDir())
        return tr("That folder doesn’t exist.");
    // Tried by really writing: QFileInfo::isWritable lies on network shares, and finding that out
    // when the recording stops would mean losing the take.
    if (!drift::canWriteBeside(QDir(clean).filePath(QStringLiteral("drift-write-test"))))
        return tr("Drift can’t write to that folder.");
    if (clean != m_recordingFolder) {
        m_recordingFolder = clean;
        QSettings().setValue(QStringLiteral("capture/folder"), m_recordingFolder);
        emit recordingFolderChanged();
    }
    return {};
}

QUrl PreferencesController::proxyFolderUrl() const
{
    return m_proxyFolder.isEmpty() ? QUrl() : QUrl::fromLocalFile(m_proxyFolder);
}

QString PreferencesController::setProxyFolder(const QString &path)
{
    if (!proxyFolderSupported())
        return tr("Choosing a folder isn’t supported on this device.");
    // The folder picker hands over a file:// URL; agents and the config hand over a path.
    const QString raw = path.trimmed().startsWith(QLatin1String("file:"), Qt::CaseInsensitive)
                            ? QUrl(path.trimmed()).toLocalFile()
                            : path.trimmed();
    const QString clean = QDir::cleanPath(raw);
    if (raw.isEmpty() || !QDir::isAbsolutePath(clean))
        return tr("Choose a folder by its full path.");
    const QFileInfo info(clean);
    if (!info.isDir())
        return tr("That folder doesn’t exist.");
    const QString cache = QDir::cleanPath(drift::reverseCacheDir());
    const QString canonical = QFileInfo(clean).canonicalFilePath();
    const QString canonicalCache = QFileInfo(cache).canonicalFilePath();
    const auto inside = [](const QString &dir, const QString &root) {
        return !root.isEmpty() && (dir == root || dir.startsWith(root + QLatin1Char('/')));
    };
    if (inside(clean, cache) || inside(canonical, canonicalCache))
        return tr("That is Drift’s own cache. Choose another folder, or pick “In Drift’s cache”.");
    if (!drift::canWriteBeside(QDir(clean).filePath(QStringLiteral("drift-write-test"))))
        return tr("Drift can’t write to that folder.");
    if (clean != m_proxyFolder) {
        m_proxyFolder = clean;
        QSettings().setValue(QStringLiteral("proxy/folder"), m_proxyFolder);
        emit proxyFolderChanged();
        m_proxyFolderBytes = -1;
        emit proxyFolderBytesChanged();
    }
    return {};
}

void PreferencesController::refreshProxyFolderUsage()
{
    const QString folder = m_proxyFolder;
    if (folder.isEmpty()) {
        if (m_proxyFolderBytes != -1) {
            m_proxyFolderBytes = -1;
            emit proxyFolderBytesChanged();
        }
        return;
    }
    (void)QtConcurrent::run([this, guard = QPointer<PreferencesController>(this), folder] {
        // Only Drift's own names, so the figure is Drift's share, not the user's other files.
        qint64 bytes = 0;
        const QFileInfoList files = QDir(folder).entryInfoList(
            {QStringLiteral("*_????????_proxy_*.mp4"), QStringLiteral("*_????????_reversed_*-*.mp4")},
            QDir::Files);
        for (const QFileInfo &file : files)
            bytes += file.size();
        if (!guard)
            return;
        QMetaObject::invokeMethod(
            guard.data(),
            [this, folder, bytes] {
                if (folder != m_proxyFolder || bytes == m_proxyFolderBytes)
                    return;
                m_proxyFolderBytes = bytes;
                emit proxyFolderBytesChanged();
            },
            Qt::QueuedConnection);
    });
}

QStringList PreferencesController::undoHistoryModes()
{
    return {QStringLiteral("project"), QStringLiteral("session"), QStringLiteral("off")};
}

void PreferencesController::setUndoHistoryMode(const QString &mode)
{
    if (!undoHistoryModes().contains(mode) || m_undoHistoryMode == mode)
        return;
    m_undoHistoryMode = mode;
    QSettings().setValue(QStringLiteral("editor/undoHistoryMode"), m_undoHistoryMode);
    emit undoHistoryModeChanged();
}

void PreferencesController::setUndoHistoryLimit(int steps)
{
    steps = qMax(0, steps);
    if (m_undoHistoryLimit == steps)
        return;
    m_undoHistoryLimit = steps;
    QSettings().setValue(QStringLiteral("editor/undoHistoryLimit"), m_undoHistoryLimit);
    emit undoHistoryLimitChanged();
}

void PreferencesController::setVaapiZeroCopy(bool enabled)
{
    if (m_vaapiZeroCopy == enabled)
        return;
    m_vaapiZeroCopy = enabled;
    QSettings settings;
#if defined(Q_OS_WIN)
    settings.setValue(QStringLiteral("preview/d3d11ZeroCopy"), m_vaapiZeroCopy);
#else
    settings.setValue(QStringLiteral("preview/vaapiZeroCopy"), m_vaapiZeroCopy);
#endif
    emit vaapiZeroCopyChanged();
    emit restartNoticeRequested(tr("Faster preview takes effect after you restart Drift."));
}

void PreferencesController::setMediaCodecZeroCopy(bool enabled)
{
    if (m_mediaCodecZeroCopy == enabled)
        return;
    m_mediaCodecZeroCopy = enabled;
    QSettings settings;
    settings.setValue(QStringLiteral("preview/mediaCodecZeroCopy"), m_mediaCodecZeroCopy);
    emit mediaCodecZeroCopyChanged();
    // ClipReader reads the setting once and latches it, so a restart is not just conservative
    // advice here — the running process really will not change behaviour.
    emit restartNoticeRequested(tr("Faster preview takes effect after you restart Drift."));
}

bool PreferencesController::mediaCodecZeroCopySupported() const
{
#if defined(Q_OS_ANDROID)
    return drift::hwaccel::availableDecodeBackends().contains(drift::hwaccel::Backend::MediaCodec);
#else
    return false;
#endif
}

bool PreferencesController::vaapiZeroCopySupported() const
{
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
    return drift::hwaccel::availableDecodeBackends().contains(drift::hwaccel::Backend::Vaapi);
#elif defined(Q_OS_WIN)
    return drift::hwaccel::availableDecodeBackends().contains(drift::hwaccel::Backend::D3d11va);
#else
    return false;
#endif
}

void PreferencesController::setPreferredGpu(const QString &id)
{
    const drift::gpu::Preference preference = drift::gpu::preferenceFromId(id);
    const QString normalized = drift::gpu::preferenceId(preference);
    if (m_preferredGpu == normalized)
        return;
    m_preferredGpu = normalized;
    drift::gpu::storePreference(preference);
    emit preferredGpuChanged();
    // Not conservative advice: the driver chose this process's GPU when it loaded.
    emit restartNoticeRequested(tr("The graphics card choice takes effect after you restart Drift."));
}

void PreferencesController::setUiGraphicsApi(const QString &id)
{
    if (m_uiGraphicsApi == id || !drift::graphics::availableApis().contains(id))
        return;
    m_uiGraphicsApi = id;
    drift::graphics::storeApi(id);
    emit uiGraphicsApiChanged();
    emit restartNoticeRequested(tr("The interface graphics API takes effect after you restart Drift."));
}

QStringList PreferencesController::uiGraphicsApis() const
{
    return drift::graphics::availableApis();
}

QString PreferencesController::uiGraphicsApiRevertedFrom() const
{
    return drift::graphics::revertedFrom();
}

bool PreferencesController::gpuPreferenceSupported() const
{
    return drift::gpu::preferenceSupported();
}

bool PreferencesController::gpuPreferenceInSystemSettings() const
{
    return drift::gpu::multipleAdapters() && drift::gpu::packagedApp();
}

void PreferencesController::setInvertTimelineScroll(bool enabled)
{
    if (m_invertTimelineScroll == enabled)
        return;
    m_invertTimelineScroll = enabled;
    QSettings settings;
    settings.setValue(QStringLiteral("timeline/invertScroll"), m_invertTimelineScroll);
    emit invertTimelineScrollChanged();
}

void PreferencesController::setAutoCrossfadeOverlaps(bool enabled)
{
    if (m_autoCrossfadeOverlaps == enabled)
        return;
    m_autoCrossfadeOverlaps = enabled;
    QSettings settings;
    settings.setValue(QStringLiteral("timeline/autoCrossfadeOverlaps"), m_autoCrossfadeOverlaps);
    emit autoCrossfadeOverlapsChanged();
}

void PreferencesController::setAutoSelectUnderPlayhead(bool enabled)
{
    if (m_autoSelectUnderPlayhead == enabled)
        return;
    m_autoSelectUnderPlayhead = enabled;
    QSettings settings;
    settings.setValue(QStringLiteral("timeline/autoSelectUnderPlayhead"), m_autoSelectUnderPlayhead);
    emit autoSelectUnderPlayheadChanged();
}

void PreferencesController::setNetworkProxy(const QString &mode, const QString &host, int port,
                                            const QString &user, const QString &password)
{
    m_networkProxyMode = mode;
    m_networkProxyHost = host.trimmed();
    m_networkProxyPort = port;
    m_networkProxyUser = user;
    m_networkProxyPassword = password;
    QSettings settings;
    settings.setValue(QStringLiteral("network/proxyMode"), m_networkProxyMode);
    settings.setValue(QStringLiteral("network/proxyHost"), m_networkProxyHost);
    settings.setValue(QStringLiteral("network/proxyPort"), m_networkProxyPort);
    settings.setValue(QStringLiteral("network/proxyUser"), m_networkProxyUser);
    settings.setValue(QStringLiteral("network/proxyPassword"), m_networkProxyPassword);
    applyNetworkProxy(m_networkProxyMode, m_networkProxyHost, m_networkProxyPort, m_networkProxyUser,
                      m_networkProxyPassword);
    emit networkProxyChanged();
}

void PreferencesController::setAutosaveIntervalSeconds(int seconds)
{
    seconds = normalizedAutosaveInterval(seconds);
    if (m_autosaveIntervalSeconds == seconds)
        return;
    m_autosaveIntervalSeconds = seconds;
    QSettings().setValue(QStringLiteral("editor/autosaveIntervalSeconds"), m_autosaveIntervalSeconds);
    emit autosaveIntervalSecondsChanged();
}

void PreferencesController::setStillDurationSeconds(double seconds)
{
    seconds = qBound(0.5, seconds, 60.0);
    if (qFuzzyCompare(m_stillDurationSeconds, seconds))
        return;
    m_stillDurationSeconds = seconds;
    QSettings().setValue(QStringLiteral("timeline/stillDurationSeconds"), m_stillDurationSeconds);
    drift::setImageClipDurationUs(drift::secondsToUs(m_stillDurationSeconds));
    emit stillDurationSecondsChanged();
}

void PreferencesController::setTransitionDurationSeconds(double seconds)
{
    seconds = qBound(0.1, seconds, 5.0);
    if (qFuzzyCompare(m_transitionDurationSeconds, seconds))
        return;
    m_transitionDurationSeconds = seconds;
    QSettings().setValue(QStringLiteral("timeline/transitionDurationSeconds"), m_transitionDurationSeconds);
    emit transitionDurationSecondsChanged();
}

void PreferencesController::pushRecentTransition(const QString &kind)
{
    if (kind.isEmpty() || (!m_recentTransitions.isEmpty() && m_recentTransitions.first() == kind))
        return;
    m_recentTransitions.removeAll(kind);
    m_recentTransitions.prepend(kind);
    while (m_recentTransitions.size() > 8)
        m_recentTransitions.removeLast();
    QSettings().setValue(QStringLiteral("timeline/recentTransitions"), m_recentTransitions);
    emit recentTransitionsChanged();
}

void PreferencesController::pushRecentTitleTemplate(const QString &id)
{
    if (id.isEmpty() || (!m_recentTitleTemplates.isEmpty() && m_recentTitleTemplates.first() == id))
        return;
    m_recentTitleTemplates.removeAll(id);
    m_recentTitleTemplates.prepend(id);
    while (m_recentTitleTemplates.size() > 8)
        m_recentTitleTemplates.removeLast();
    QSettings().setValue(QStringLiteral("text/recentTitleTemplates"), m_recentTitleTemplates);
    emit recentTitleTemplatesChanged();
}

void PreferencesController::pushRecentFont(const QString &family)
{
    if (family.isEmpty() || (!m_recentFonts.isEmpty() && m_recentFonts.first() == family))
        return;
    m_recentFonts.removeAll(family);
    m_recentFonts.prepend(family);
    while (m_recentFonts.size() > 8)
        m_recentFonts.removeLast();
    QSettings().setValue(QStringLiteral("text/recentFonts"), m_recentFonts);
    emit recentFontsChanged();
}

QStringList PreferencesController::assetSearchHistory(const QString &key) const
{
    const QString json = QSettings().value(QStringLiteral("assetSearchHistory/%1/json").arg(key)).toString();
    return QJsonDocument::fromJson(json.toUtf8()).toVariant().toStringList();
}

void PreferencesController::setAssetSearchHistory(const QString &key, const QStringList &entries)
{
    QSettings().setValue(QStringLiteral("assetSearchHistory/%1/json").arg(key),
                         QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(entries))
                                               .toJson(QJsonDocument::Compact)));
}

namespace {

void storePerformance(const char *key, int value)
{
    QSettings().setValue(QStringLiteral("performance/") + QLatin1String(key), value);
}

}

void PreferencesController::loadPerformanceSettings()
{
    namespace t = drift::tuning;
    const QSettings settings;
    const auto read = [&settings](const char *key, int fallback) {
        return settings.value(QStringLiteral("performance/") + QLatin1String(key), fallback).toInt();
    };
    t::staleFrameLagMs.store(qBound(0, read("staleFrameLagMs", t::Defaults::staleFrameLagMs), 1000), std::memory_order_relaxed);
    t::readAheadMs.store(qBound(0, read("readAheadMs", t::Defaults::readAheadMs), 5000), std::memory_order_relaxed);
    t::targetPoolMax.store(qBound(4, read("targetPoolMax", t::Defaults::targetPoolMax), 64), std::memory_order_relaxed);
    t::targetPoolMiB.store(qBound(0, read("targetPoolMiB", t::Defaults::targetPoolMiB), 4096), std::memory_order_relaxed);
    t::uploadCacheMax.store(qBound(8, read("uploadCacheMax", t::Defaults::uploadCacheMax), 96), std::memory_order_relaxed);
    t::uploadCacheMiB.store(qBound(0, read("uploadCacheMiB", t::Defaults::uploadCacheMiB), 4096), std::memory_order_relaxed);
    t::readerHistoryMiB.store(qBound(0, read("readerHistoryMiB", t::Defaults::readerHistoryMiB), 1024), std::memory_order_relaxed);
    t::frameCacheMiB.store(normalizedFrameCacheMiB(read("frameCacheMiB", t::Defaults::frameCacheMiB)), std::memory_order_relaxed);
    t::continuousReadAhead.store(read("continuousReadAhead", t::Defaults::continuousReadAhead ? 1 : 0) != 0, std::memory_order_relaxed);
    t::preferHardwareExport.store(read("preferHardwareExport", t::Defaults::preferHardwareExport ? 1 : 0) != 0, std::memory_order_relaxed);
}

int PreferencesController::staleFrameLagMs() const
{
    return drift::tuning::staleFrameLagMs.load(std::memory_order_relaxed);
}

void PreferencesController::setStaleFrameLagMs(int value)
{
    value = qBound(0, value, 1000);
    if (drift::tuning::staleFrameLagMs.exchange(value, std::memory_order_relaxed) == value)
        return;
    storePerformance("staleFrameLagMs", value);
    emit performanceChanged();
}

int PreferencesController::readAheadMs() const
{
    return drift::tuning::readAheadMs.load(std::memory_order_relaxed);
}

void PreferencesController::setReadAheadMs(int value)
{
    value = qBound(0, value, 5000);
    if (drift::tuning::readAheadMs.exchange(value, std::memory_order_relaxed) == value)
        return;
    storePerformance("readAheadMs", value);
    emit performanceChanged();
}

int PreferencesController::targetPoolMax() const
{
    return drift::tuning::targetPoolMax.load(std::memory_order_relaxed);
}

void PreferencesController::setTargetPoolMax(int value)
{
    value = qBound(4, value, 64);
    if (drift::tuning::targetPoolMax.exchange(value, std::memory_order_relaxed) == value)
        return;
    storePerformance("targetPoolMax", value);
    emit performanceChanged();
}

int PreferencesController::targetPoolMiB() const
{
    return drift::tuning::targetPoolMiB.load(std::memory_order_relaxed);
}

void PreferencesController::setTargetPoolMiB(int value)
{
    value = qBound(0, value, 4096);
    if (drift::tuning::targetPoolMiB.exchange(value, std::memory_order_relaxed) == value)
        return;
    storePerformance("targetPoolMiB", value);
    emit performanceChanged();
}

int PreferencesController::uploadCacheMax() const
{
    return drift::tuning::uploadCacheMax.load(std::memory_order_relaxed);
}

void PreferencesController::setUploadCacheMax(int value)
{
    value = qBound(8, value, 96);
    if (drift::tuning::uploadCacheMax.exchange(value, std::memory_order_relaxed) == value)
        return;
    storePerformance("uploadCacheMax", value);
    emit performanceChanged();
}

int PreferencesController::uploadCacheMiB() const
{
    return drift::tuning::uploadCacheMiB.load(std::memory_order_relaxed);
}

void PreferencesController::setUploadCacheMiB(int value)
{
    value = qBound(0, value, 4096);
    if (drift::tuning::uploadCacheMiB.exchange(value, std::memory_order_relaxed) == value)
        return;
    storePerformance("uploadCacheMiB", value);
    emit performanceChanged();
}

int PreferencesController::readerHistoryMiB() const
{
    return drift::tuning::readerHistoryMiB.load(std::memory_order_relaxed);
}

void PreferencesController::setReaderHistoryMiB(int value)
{
    value = qBound(0, value, 1024);
    if (drift::tuning::readerHistoryMiB.exchange(value, std::memory_order_relaxed) == value)
        return;
    storePerformance("readerHistoryMiB", value);
    emit performanceChanged();
}

int PreferencesController::frameCacheMiB() const
{
    return drift::tuning::frameCacheMiB.load(std::memory_order_relaxed);
}

void PreferencesController::setFrameCacheMiB(int value)
{
    value = normalizedFrameCacheMiB(value);
    if (drift::tuning::frameCacheMiB.exchange(value, std::memory_order_relaxed) == value)
        return;
    storePerformance("frameCacheMiB", value);
    emit performanceChanged();
}

bool PreferencesController::continuousReadAhead() const
{
    return drift::tuning::continuousReadAhead.load(std::memory_order_relaxed);
}

void PreferencesController::setContinuousReadAhead(bool enabled)
{
    if (drift::tuning::continuousReadAhead.exchange(enabled, std::memory_order_relaxed) == enabled)
        return;
    storePerformance("continuousReadAhead", enabled ? 1 : 0);
    emit performanceChanged();
}

bool PreferencesController::preferHardwareExport() const
{
    return drift::tuning::preferHardwareExport.load(std::memory_order_relaxed);
}

void PreferencesController::setPreferHardwareExport(bool enabled)
{
    if (drift::tuning::preferHardwareExport.exchange(enabled, std::memory_order_relaxed) == enabled)
        return;
    storePerformance("preferHardwareExport", enabled ? 1 : 0);
    emit performanceChanged();
}

void PreferencesController::resetPerformanceDefaults()
{
    namespace t = drift::tuning;
    QSettings settings;
    settings.remove(QStringLiteral("performance"));
    t::staleFrameLagMs.store(t::Defaults::staleFrameLagMs, std::memory_order_relaxed);
    t::readAheadMs.store(t::Defaults::readAheadMs, std::memory_order_relaxed);
    t::targetPoolMax.store(t::Defaults::targetPoolMax, std::memory_order_relaxed);
    t::targetPoolMiB.store(t::Defaults::targetPoolMiB, std::memory_order_relaxed);
    t::uploadCacheMax.store(t::Defaults::uploadCacheMax, std::memory_order_relaxed);
    t::uploadCacheMiB.store(t::Defaults::uploadCacheMiB, std::memory_order_relaxed);
    t::readerHistoryMiB.store(t::Defaults::readerHistoryMiB, std::memory_order_relaxed);
    t::frameCacheMiB.store(t::Defaults::frameCacheMiB, std::memory_order_relaxed);
    t::continuousReadAhead.store(t::Defaults::continuousReadAhead, std::memory_order_relaxed);
    t::preferHardwareExport.store(t::Defaults::preferHardwareExport, std::memory_order_relaxed);
    emit performanceChanged();
}

QString PreferencesController::cacheLocation() const
{
    const QString custom = QSettings().value(QStringLiteral("storage/cacheDir")).toString().trimmed();
    return custom.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
                            : drift::customCacheRoot(custom);
}

bool PreferencesController::cacheLocationCustom() const
{
    return !QSettings().value(QStringLiteral("storage/cacheDir")).toString().trimmed().isEmpty();
}

bool PreferencesController::cacheLocationPendingRestart() const
{
    return QDir::cleanPath(cacheLocation()) != QDir::cleanPath(drift::cacheRoot());
}

void PreferencesController::setCacheLocation(const QUrl &folder)
{
    const QString path = folder.toLocalFile();
    if (path.isEmpty())
        return;
    QSettings().setValue(QStringLiteral("storage/cacheDir"), QDir::cleanPath(path));
    emit cacheLocationChanged();
}

void PreferencesController::resetCacheLocation()
{
    QSettings().remove(QStringLiteral("storage/cacheDir"));
    emit cacheLocationChanged();
}

void PreferencesController::refreshCacheSize()
{
    runCacheJob(false);
}

void PreferencesController::clearCache()
{
    runCacheJob(true);
}

void PreferencesController::runCacheJob(bool clear)
{
    if (m_cacheBusy)
        return;
    m_cacheBusy = true;
    emit cacheSizeChanged();
    // The active root, not the pending setting: this is what the session is actually writing to.
    const QString root = drift::cacheRoot();
    auto *watcher = new QFutureWatcher<qint64>(this);
    connect(watcher, &QFutureWatcher<qint64>::finished, this, [this, watcher] {
        m_cacheSizeBytes = watcher->result();
        m_cacheBusy = false;
        watcher->deleteLater();
        emit cacheSizeChanged();
    });
    watcher->setFuture(QtConcurrent::run([root, clear] {
        if (clear)
            clearCacheFolder(root);
        return cacheFolderSize(root);
    }));
}

void PreferencesController::installUiTranslators()
{
    QCoreApplication *app = QCoreApplication::instance();
    if (!app)
        return;

    app->removeTranslator(&g_appTranslator);
    app->removeTranslator(&g_qtTranslator);

    const QLocale locale = uiLocaleFromStored();
    QLocale::setDefault(locale);
    QGuiApplication::setLayoutDirection(locale.textDirection());

    const QString translationsDir = QLibraryInfo::path(QLibraryInfo::TranslationsPath);
    if (g_qtTranslator.load(locale, QStringLiteral("qtbase"), QStringLiteral("_"), translationsDir))
        app->installTranslator(&g_qtTranslator);

    if (locale.language() == QLocale::English)
        return;

    if (g_appTranslator.load(locale, QStringLiteral("drift"), QStringLiteral("_"), QStringLiteral(":/i18n")))
        app->installTranslator(&g_appTranslator);
}

QVariantList PreferencesController::uiLanguages() const
{
    QVariantList languages;

    QVariantMap system;
    system.insert(QStringLiteral("id"), QString());
    system.insert(QStringLiteral("label"), tr("System default"));
    languages.append(system);

    QVariantMap english;
    english.insert(QStringLiteral("id"), QStringLiteral("en"));
    english.insert(QStringLiteral("label"), languageLabel(QStringLiteral("en")));
    languages.append(english);

    QStringList codes;
    const QDir dir(QStringLiteral(":/i18n"));
    const QStringList files = dir.entryList({QStringLiteral("drift_*.qm")}, QDir::Files);
    for (const QString &file : files) {
        if (!file.startsWith(QStringLiteral("drift_")) || !file.endsWith(QStringLiteral(".qm")))
            continue;
        const QString code = file.mid(6, file.size() - 9); // strip drift_ and .qm
        if (code.isEmpty() || code.compare(QStringLiteral("en"), Qt::CaseInsensitive) == 0)
            continue;
        if (!codes.contains(code))
            codes.append(code);
    }
    codes.sort(Qt::CaseInsensitive);
    for (const QString &code : codes) {
        QVariantMap entry;
        entry.insert(QStringLiteral("id"), code);
        entry.insert(QStringLiteral("label"), languageLabel(code));
        languages.append(entry);
    }
    return languages;
}

void PreferencesController::setUiLanguage(const QString &language)
{
    const QString normalized = language.trimmed();
    const bool alreadyChosen = storedUiLanguageChosen();
    if (m_uiLanguage == normalized && alreadyChosen && !m_needsUiLanguagePrompt)
        return;
    m_uiLanguage = normalized;
    QSettings settings;
    if (m_uiLanguage.isEmpty())
        settings.remove(QStringLiteral("ui/language"));
    else
        settings.setValue(QStringLiteral("ui/language"), m_uiLanguage);
    markUiLanguageChosen();
    m_needsUiLanguagePrompt = false;
    installUiTranslators();
    emit uiLanguageChanged();
}

void PreferencesController::chooseUiLanguage(const QString &code)
{
    setUiLanguage(code);
}

double PreferencesController::storedUiScale()
{
    const QVariant stored = QSettings().value(QStringLiteral("ui/scale"));
    if (!stored.isValid())
        return 1.0;
    bool ok = false;
    const double value = stored.toDouble(&ok);
    if (!ok)
        return 1.0;
    return normalizeUiScale(value);
}

void PreferencesController::autoUiScaleOnce(int shortSide, double osDisplayScale)
{
    QSettings settings;
    if (settings.value(QStringLiteral("ui/autoScaleDone")).toBool())
        return;
    settings.setValue(QStringLiteral("ui/autoScaleDone"), true);
    if (shortSide <= 0 || osDisplayScale <= 0.0)
        return;
    // The layout is designed at 1080 rows; keep that much of the UI on screen at any resolution.
    const double scale = normalizeUiScale(shortSide / 1080.0);
    qInfo("PreferencesController: auto interface size %.0f%% for %d rows at %.0f%% display scale",
          scale * 100.0, shortSide, osDisplayScale * 100.0);
    if (qFuzzyCompare(scale, 1.0))
        settings.remove(QStringLiteral("ui/scale"));
    else
        settings.setValue(QStringLiteral("ui/scale"), scale);
}

void PreferencesController::applyStoredUiScale(double osDisplayScale)
{
    if (osDisplayScale > 0.0)
        g_osDisplayScale = osDisplayScale;
    // A shell or .desktop Exec=QT_SCALE_FACTOR=… stays the escape hatch.
    if (qEnvironmentVariableIsSet("QT_SCALE_FACTOR"))
        return;
    const double stored = storedUiScale();
    if (stored <= 0.0)
        return;
    const double factor = stored / g_osDisplayScale;
    if (qFuzzyCompare(factor, 1.0))
        return;
    qputenv("QT_SCALE_FACTOR", QByteArray::number(factor, 'g', 4));
    g_uiScaleFromSettings = true;
}

double PreferencesController::appliedUiScale() const
{
    return appliedUiScaleFromEnvironment();
}

double PreferencesController::systemUiScale() const
{
    return g_osDisplayScale;
}

bool PreferencesController::uiScaleNeedsRestart() const
{
    if (m_uiScale <= 0.0)
        return g_uiScaleFromSettings;
    return !qFuzzyCompare(m_uiScale, appliedUiScaleFromEnvironment());
}

void PreferencesController::setUiScale(double scale)
{
    const double normalized = normalizeUiScale(scale);
    if (qFuzzyCompare(m_uiScale, normalized))
        return;
    m_uiScale = normalized;
    QSettings settings;
    if (qFuzzyCompare(m_uiScale, 1.0))
        settings.remove(QStringLiteral("ui/scale"));
    else
        settings.setValue(QStringLiteral("ui/scale"), m_uiScale);
    emit uiScaleChanged();
}

QString PreferencesController::storedInterfaceShell()
{
    const QString value = QSettings().value(QStringLiteral("ui/shell")).toString();
    if (value == QLatin1String("desktop") || value == QLatin1String("mobile"))
        return value;
    return QStringLiteral("auto");
}

QString PreferencesController::resolveInterfaceShell(const QString &shell)
{
    if (shell == QLatin1String("desktop") || shell == QLatin1String("mobile"))
        return shell;
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    // Tablets (smallest logical side >= 600 dp), DeX, ChromeOS and Android PCs get the desktop
    // shell; phones the touch one.
#ifdef Q_OS_ANDROID
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (context.isValid()) {
        const bool desktop = QJniObject::callStaticMethod<jboolean>(
            "org/cutwire/drift/DesktopMode", "isDesktop", "(Landroid/content/Context;)Z", context.object());
        QJniEnvironment().checkAndClearExceptions();
        if (desktop)
            return QStringLiteral("desktop");
    }
#endif
    if (const QScreen *screen = QGuiApplication::primaryScreen()) {
        const QSize size = screen->size();
        if (qMin(size.width(), size.height()) >= 600)
            return QStringLiteral("desktop");
    }
    return QStringLiteral("mobile");
#else
    return QStringLiteral("desktop");
#endif
}

void PreferencesController::setAppliedShell(const QString &shell)
{
    g_appliedShell = resolveInterfaceShell(shell);
}

QString PreferencesController::appliedShell() const
{
    return g_appliedShell.isEmpty() ? resolveInterfaceShell(QString()) : g_appliedShell;
}

bool PreferencesController::interfaceShellNeedsRestart() const
{
    return resolveInterfaceShell(m_interfaceShell) != appliedShell();
}

void PreferencesController::setInterfaceShell(const QString &shell)
{
    const QString normalized = (shell == QLatin1String("desktop") || shell == QLatin1String("mobile"))
                                       ? shell
                                       : QStringLiteral("auto");
    if (m_interfaceShell == normalized)
        return;
    m_interfaceShell = normalized;
    QSettings settings;
    if (m_interfaceShell == QLatin1String("auto"))
        settings.remove(QStringLiteral("ui/shell"));
    else
        settings.setValue(QStringLiteral("ui/shell"), m_interfaceShell);
    emit interfaceShellChanged();
}

bool PreferencesController::canRestart() const
{
#ifdef Q_OS_WASM
    return false;
#else
    return !qEnvironmentVariableIsSet("FLATPAK_ID");
#endif
}

bool PreferencesController::quickSetupNeeded()
{
#ifdef Q_OS_WASM
    return false;
#else
    return !QSettings().value(QStringLiteral("setup/quickSetupDone"), false).toBool();
#endif
}

bool PreferencesController::takeStartProject()
{
    QSettings settings;
    const bool pending = settings.value(QStringLiteral("setup/startProject"), false).toBool();
    if (pending)
        settings.remove(QStringLiteral("setup/startProject"));
    return pending;
}

void PreferencesController::completeQuickSetup(bool startProject)
{
    QSettings settings;
    settings.setValue(QStringLiteral("setup/quickSetupDone"), true);
    if (startProject)
        settings.setValue(QStringLiteral("setup/startProject"), true);
    settings.sync();
    if (m_needsUiLanguagePrompt) {
        markUiLanguageChosen();
        m_needsUiLanguagePrompt = false;
        emit uiLanguageChanged();
    }
    emit quickSetupCompleted();
}

void PreferencesController::rerunQuickSetup()
{
    QSettings settings;
    settings.setValue(QStringLiteral("setup/quickSetupDone"), false);
    settings.sync();
    restartApp();
}

QString PreferencesController::exportSettings(const QUrl &url)
{
    QSettings settings;
    QJsonObject values;
    for (const QString &key : settings.allKeys()) {
        if (isMachineOrSecretSetting(key))
            continue;
        const QVariant value = settings.value(key);
        if (value.typeId() == QMetaType::QByteArray)
            continue;
        const QJsonValue json = QJsonValue::fromVariant(value);
        if (json.isNull() || json.isUndefined())
            continue;
        values.insert(key, json);
    }

    const QJsonObject root{{QStringLiteral("drift_settings"), 1}, {QStringLiteral("values"), values}};
    const QByteArray data = QJsonDocument(root).toJson(QJsonDocument::Indented);
    std::unique_ptr<QFile> file = AndroidUri::openForWrite(url);
    if (!file || file->write(data) != data.size())
        return tr("Could not write the settings file.");
    return {};
}

QString PreferencesController::importSettings(const QUrl &url)
{
    std::unique_ptr<QFile> file = AndroidUri::openForRead(url);
    if (!file)
        return tr("Could not open the settings file.");
    QJsonParseError error;
    const QJsonObject root = QJsonDocument::fromJson(file->readAll(), &error).object();
    if (error.error != QJsonParseError::NoError
        || root.value(QStringLiteral("drift_settings")).toInt() != 1)
        return tr("That file is not a Drift settings export.");

    const QJsonObject values = root.value(QStringLiteral("values")).toObject();
    QSettings settings;
    for (auto it = values.begin(); it != values.end(); ++it) {
        if (!isMachineOrSecretSetting(it.key()))
            settings.setValue(it.key(), it.value().toVariant());
    }
    settings.sync();
    emit restartNoticeRequested(tr("Settings imported. Restart Drift to apply them all."));
    return {};
}

void PreferencesController::restartApp()
{
    if (!canRestart())
        return;
#ifdef Q_OS_ANDROID
    QSettings().sync();
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    QJniObject::callStaticMethod<void>("org/cutwire/drift/AppRestart", "restart",
                                       "(Landroid/content/Context;)V", context.object());
#elif !defined(Q_OS_WASM)
    if (m_relaunchOnQuit)
        return;
    m_relaunchOnQuit = true;
    connect(qApp, &QCoreApplication::aboutToQuit, this, [] {
        // --shell= would override the preference that prompted the restart.
        QStringList args = QCoreApplication::arguments().mid(1);
        args.removeIf([](const QString &arg) { return arg.startsWith(QLatin1String("--shell=")); });
        // Inside an AppImage the binary lives in a mount that goes away with this process, and
        // the runtime's variables point at it; relaunch the image itself with them cleared.
        const QString appImage = qEnvironmentVariable("APPIMAGE");
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        if (!appImage.isEmpty()) {
            for (const char *name : {"APPIMAGE", "APPDIR", "ARGV0", "OWD", "LD_LIBRARY_PATH",
                                     "QT_PLUGIN_PATH", "QML2_IMPORT_PATH", "QML_IMPORT_PATH",
                                     "QT_QPA_PLATFORM_PLUGIN_PATH"})
                env.remove(QString::fromLatin1(name));
        }
        // Otherwise the child would take this run's scale as an explicit override and ignore a
        // ui/scale change made in the same session.
        if (g_uiScaleFromSettings)
            env.remove(QStringLiteral("QT_SCALE_FACTOR"));
        QProcess process;
        process.setProgram(appImage.isEmpty() ? QCoreApplication::applicationFilePath() : appImage);
        process.setArguments(args);
        process.setProcessEnvironment(env);
        process.startDetached();
    });
#endif
}

#include "moc_PreferencesController.cpp"
