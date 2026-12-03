#include "app/AddonInstallCli.h"

#include "app/online/addons/AddonManager.h"
#include "engine/addons/AddonRegistry.h"

#include <QByteArray>
#include <QDir>
#include <QEventLoop>
#include <QHash>
#include <QSet>
#include <QStringList>
#include <QVariantMap>

#include <cmath>
#include <cstdio>

namespace drift::addon {

bool wantsAddonInstall(int argc, char *argv[])
{
    for (int i = 1; i < argc; ++i) {
        const QByteArray arg(argv[i]);
        if (arg == "--install-addons" || arg == "--addons-root")
            return true;
    }
    return false;
}

int runAddonInstall(int argc, char *argv[])
{
    QStringList ids;
    QString root;
    bool listGiven = false;
    for (int i = 1; i < argc; ++i) {
        const QByteArray arg(argv[i]);
        if (arg == "--install-addons" && i + 1 < argc) {
            listGiven = true;
            for (const QString &id : QString::fromLocal8Bit(argv[++i]).split(QLatin1Char(','), Qt::SkipEmptyParts)) {
                if (!id.trimmed().isEmpty() && !ids.contains(id.trimmed()))
                    ids.append(id.trimmed());
            }
        } else if (arg == "--addons-root" && i + 1 < argc) {
            root = QString::fromLocal8Bit(argv[++i]);
        }
    }
    if (!listGiven || ids.isEmpty()) {
        std::fprintf(stderr, "--install-addons needs a comma-separated list of addon ids\n");
        return 2;
    }
    if (!root.isEmpty()) {
        if (!QDir().mkpath(root)) {
            std::fprintf(stderr, "Cannot create %s\n", qPrintable(root));
            return 1;
        }
        // Before the manager exists: it creates its download cache and reads the index from here.
        setAddonsDir(root);
    }
    std::fprintf(stderr, "Installing add-ons into %s\n", qPrintable(addonsDir()));

    AddonManager manager;

    // A cached index can be hours old and its signed download links expire after one, so always
    // start from a fresh one. The constructor may already have asked for it.
    if (!manager.refreshing())
        manager.refresh(true);
    if (manager.refreshing()) {
        QEventLoop loop;
        QObject::connect(&manager, &AddonManager::refreshingChanged, &loop, [&] {
            if (!manager.refreshing())
                loop.quit();
        });
        loop.exec();
    }

    int failures = 0;
    for (const QString &id : std::as_const(ids)) {
        const QVariantMap row = manager.entry(id);
        if (row.isEmpty()) {
            std::fprintf(stderr, "%s: unknown add-on id\n", qPrintable(id));
            ++failures;
        } else if (row.value(QStringLiteral("state")).toString() == QLatin1String("needs-newer-app")) {
            std::fprintf(stderr, "%s: needs Drift %s or newer\n", qPrintable(id),
                         qPrintable(row.value(QStringLiteral("minAppVersion")).toString()));
            ++failures;
        }
    }
    if (failures > 0) {
        if (!manager.status().isEmpty())
            std::fprintf(stderr, "%s\n", qPrintable(manager.status()));
        return 1;
    }

    const QVariantMap plan = manager.planInstall(ids);
    const QVariantList missing = plan.value(QStringLiteral("missing")).toList();
    for (const QVariant &value : missing) {
        const QVariantMap entry = value.toMap();
        std::fprintf(stderr, "%s: needs %s, which no add-on on the store provides\n",
                     qPrintable(entry.value(QStringLiteral("forId")).toString()),
                     qPrintable(entry.value(QStringLiteral("requirement")).toString()));
    }
    if (!missing.isEmpty())
        return 1;

    const QStringList planned = plan.value(QStringLiteral("ids")).toStringList();
    QSet<QString> pending(planned.cbegin(), planned.cend());
    for (const QString &id : std::as_const(ids)) {
        if (!pending.contains(id))
            std::fprintf(stderr, "%s: already installed\n", qPrintable(id));
    }

    if (!pending.isEmpty()) {
        QEventLoop loop;
        QHash<QString, QString> lastLine;
        const auto settle = [&](const QString &id) {
            pending.remove(id);
            if (pending.isEmpty())
                loop.quit();
        };
        // progressChanged fires many times a second while downloading; print a line per phase
        // and per tenth so a build log stays readable.
        QObject::connect(&manager, &AddonManager::progressChanged, &loop,
                         [&](const QString &id, double fraction, const QString &phase) {
                             const QString line = QStringLiteral("%1: %2 %3%")
                                                      .arg(id, phase.toLower())
                                                      .arg(int(std::floor(fraction * 10.0)) * 10);
                             if (lastLine.value(id) == line)
                                 return;
                             lastLine.insert(id, line);
                             std::fprintf(stderr, "%s\n", qPrintable(line));
                         });
        QObject::connect(&manager, &AddonManager::transferSucceeded, &loop, [&](const QString &id) {
            std::fprintf(stderr, "%s: installed\n", qPrintable(id));
            settle(id);
        });
        QObject::connect(&manager, &AddonManager::transferFailed, &loop,
                         [&](const QString &id, const QString &reason) {
                             std::fprintf(stderr, "%s: failed: %s\n", qPrintable(id), qPrintable(reason));
                             ++failures;
                             settle(id);
                         });
        manager.installMany(ids);
        if (!pending.isEmpty())
            loop.exec();
    }

    // What the registry now holds is the answer, whatever the signals said.
    reloadAddonRegistry();
    for (const QString &id : std::as_const(ids)) {
        if (!installedAddon(id)) {
            if (failures == 0)
                std::fprintf(stderr, "%s: not installed\n", qPrintable(id));
            ++failures;
        }
    }
    return failures > 0 ? 1 : 0;
}

} // namespace drift::addon
