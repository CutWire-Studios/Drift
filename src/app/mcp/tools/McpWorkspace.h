#pragma once

#include <QJsonObject>
#include <QString>

class AppController;

// Files for an agent that reaches Drift only through MCP: list_files (headless only) and import_url,
// both confined to one workspace folder when headless, and the `url` an output inside it is served at.
namespace drift::mcp::workspace {

// $DRIFT_WORKSPACE, else the working directory Drift was started in, canonical. Empty when it does
// not exist.
QString root();

// list_files: one folder under root(). `dir` is relative to the root (or absolute inside it);
// `..` and symlinks leading out are refused.
QJsonObject listFiles(const QString &dir, const QString &glob);

// import_url: starts a JobRegistry job that downloads an http(s) URL into `dir` and, when `import`
// is set, imports the file into the bin. Headless, `dir` is relative to root() (or absolute inside
// it) and defaults to <root>/downloads/; in a window it is any absolute folder and defaults to
// <app data>/downloads/. Returns {job_id} or an error.
QJsonObject importUrl(AppController *controller, const QString &url, const QString &name, const QString &dir,
                      bool import);

// $DRIFT_FILES_URL plus `path` relative to root(), with each segment percent-encoded, for an
// output written inside the workspace that a file server publishes; empty otherwise. The file
// itself need not exist yet (an export that is still encoding).
QString fileUrl(const QString &path);

} // namespace drift::mcp::workspace
