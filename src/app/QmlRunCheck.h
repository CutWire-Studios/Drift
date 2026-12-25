#pragma once

#include <QString>

class QObject;
class QQmlApplicationEngine;
class QQuickWindow;

// The automated QML runs (--preview-shot, --preview-load-only, --smoke-load; driven by
// scripts/dev/previews.py and smoke_load.py). Collects every QML diagnostic of the process and walks
// each tracked window through created -> active -> ready -> presented -> teardown. A window that
// cannot leave a phase before the watchdog fires, any diagnostic its fixture did not declare in
// expectedDiagnostics, or an unclean exit makes the process exit nonzero. The records go to
// --diagnostics-out as JSON lines, ending with a "complete" record.
namespace drift::qmlcheck {

// Before the QML engine exists. Chains the message handler that was installed before it.
// failureShotDir: where a failing preview window is saved as <name>.failure.png ("" for none).
void install(const QString &outPath, const QString &failureShotDir, int watchdogSeconds);
// Takes over the engine's warnings, which then reach the log through the chained handler.
void watchEngine(QQmlApplicationEngine *engine);
// Registered before the root is loaded, so diagnostics raised while it is created are its own.
int addTarget(const QString &name);
// host: the PreviewHost window, or null when it could not be created.
void watchPreview(int target, QObject *host);
// shell: Shell.qml's root; window: the shell window it built.
void watchShell(int target, QObject *shell, QQuickWindow *window, bool mobile);
void fail(int target, const QString &reason);
// After main's body has returned, so teardown diagnostics are in. Matches the expectations, writes
// the records, restores the previous handler and returns the process exit code.
int finish(int exitCode);

} // namespace drift::qmlcheck
