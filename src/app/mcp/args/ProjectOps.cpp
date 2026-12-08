#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/args/ProjectArgs.h"
#include "app/mcp/tools/McpDispatcher.h"

template <>
struct glz::meta<drift::mcp::ChapterFormat>
{
    using enum drift::mcp::ChapterFormat;
    static constexpr auto value = glz::enumerate(txt, csv, json);
};

template <>
struct glz::json_schema<drift::mcp::ExportChaptersArgs>
{
    schema format{.description = "Output format: txt (YouTube timestamps), csv, or json",
                  .defaultValue = std::string_view("txt")};
    schema path{.description = "Optional absolute output file path"};
};

namespace drift::mcp {

void addProjectOps(QList<RegisteredOp> &ops)
{
    ops.append(makeOp<&McpDispatcher::opExportChapters>({
        .name = "export_chapters",
        .toolbox = "project",
        .when = "Export timeline bookmarks as chapters",
        .description = "Export timeline bookmarks as chapters in txt (YouTube timestamps, default), csv, or json. "
                       "When path is omitted, returns {format, count, content} directly without writing to disk; "
                       "when path is given, writes the file atomically and also returns path (and url when inside "
                       "the workspace).",
        .idempotent = true,
    }));
}

} // namespace drift::mcp
