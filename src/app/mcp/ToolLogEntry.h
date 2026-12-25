#pragma once

#include <QString>
#include <QtCore/qobjectdefs.h>

namespace drift::mcp {

// One row of the agent log: a call from the MCP server or a local op. A pending row is still running;
// ms is 0 until the call finishes.
struct ToolLogEntry
{
    Q_GADGET
    Q_PROPERTY(int id MEMBER id FINAL)
    Q_PROPERTY(qint64 time MEMBER time FINAL)
    Q_PROPERTY(QString tool MEMBER tool FINAL)
    Q_PROPERTY(QString summary MEMBER summary FINAL)
    Q_PROPERTY(QString source MEMBER source FINAL)
    Q_PROPERTY(bool pending MEMBER pending FINAL)
    Q_PROPERTY(bool ok MEMBER ok FINAL)
    Q_PROPERTY(QString error MEMBER error FINAL)
    Q_PROPERTY(qint64 ms MEMBER ms FINAL)
public:
    int id = 0;
    qint64 time = 0;
    QString tool;
    QString summary;
    QString source;
    bool pending = false;
    bool ok = true;
    QString error;
    qint64 ms = 0;
    bool operator==(const ToolLogEntry &) const = default;
};

} // namespace drift::mcp
