#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/args/MarketArgs.h"
#include "app/mcp/tools/McpDispatcher.h"

template <>
struct glz::meta<drift::mcp::MarketPreviewImage>
{
    using enum drift::mcp::MarketPreviewImage;
    static constexpr auto value = glz::enumerate(thumb, preview);
};

template <>
struct glz::json_schema<drift::mcp::MarketStatusArgs>
{
    schema source{.description = "Source id for the full detail of one source"};
    schema layout{.description = "Include the pages and sections"};
    schema refresh{.description = "Re-fetch the manifest from the server first"};
};

template <>
struct glz::json_schema<drift::mcp::MarketSearchArgs>
{
    schema source{.description = "Source id from market_status"};
    schema section{.description = "page/section from market_status({layout:true}); runs that section's binding"};
    schema q{.description = "Free-text query; empty = featured"};
    schema category{.description = "Category id from market_status"};
    schema sort{.description = "Sort id from market_status"};
    schema period{.description = "Trending window, for sources that have one"};
    schema provider{.description = "Provider id; * searches all of them"};
    schema filters{.description = "Filter id -> value, using the filters market_status lists for the source"};
    schema limit{.description = "Items per page", .defaultValue = 24, .minimum = 1.0, .maximum = 50.0};
    schema cursor{.description = "next_cursor from an earlier result"};
    schema more{.description = "Fetch the next page of the previous search instead of a new one"};
    schema type{.description = "Alias for source:\"stock.<type>\""};
};

template <>
struct glz::json_schema<drift::mcp::MarketItemArgs>
{
    schema source{.description = "Source id"};
    schema id{.description = "Item id from market_search"};
};

template <>
struct glz::json_schema<drift::mcp::MarketResolveArgs>
{
    schema url{.description = "Page URL the user pasted"};
    schema wait{.description = "Seconds to wait for the link to resolve", .defaultValue = 90, .minimum = 1.0, .maximum = 300.0};
};

template <>
struct glz::json_schema<drift::mcp::MarketPreviewArgs>
{
    schema source{.description = "Source id"};
    schema id{.description = "Item id"};
    schema what{.description = "Which image", .defaultValue = std::string_view("thumb")};
    schema image{.description = "Return the image itself", .defaultValue = true};
    schema max{.description = "Longest side in pixels", .defaultValue = 512, .minimum = 128.0, .maximum = 1024.0};
};

template <>
struct glz::json_schema<drift::mcp::MarketPlaceArgs>
{
    schema at{.description = "Timeline seconds (default: playhead)"};
    schema track{.description = "Track index"};
    schema new_track{.description = "Place on a new track"};
};

template <>
struct glz::json_schema<drift::mcp::MarketInstallArgs>
{
    schema source{.description = "Source id"};
    schema id{.description = "Item id from market_search or market_resolve"};
    schema variant{.description = "Variant id from market_item (default: the source's default)"};
    schema dir{.description = "Absolute folder to save into (stock sources only; default: Drift's own media area)"};
    schema wait{.description = "Seconds to block for completion; 0 returns immediately",
                .defaultValue = 0,
                .minimum = 0.0,
                .maximum = 600.0};
};

template <>
struct glz::json_schema<drift::mcp::MarketDownloadsArgs>
{
    schema kind{.description = "Only jobs of this kind"};
    schema clear{.description = "Forget finished, failed and cancelled jobs"};
};

template <>
struct glz::json_schema<drift::mcp::MarketCancelDownloadArgs>
{
    schema id{.description = "Job id from market_downloads"};
};

template <>
struct glz::json_schema<drift::mcp::MarketRetryDownloadArgs>
{
    schema id{.description = "Job id from market_downloads"};
};

template <>
struct glz::json_schema<drift::mcp::MarketOpenItemArgs>
{
    schema source{.description = "Source id"};
    schema id{.description = "Item id"};
};

template <>
struct glz::json_schema<drift::mcp::MarketOpenArgs>
{
    schema page{.description = "Page id"};
    schema tab{.description = "\"downloads\" for the downloads tab"};
};

namespace drift::mcp {

void addMarketOps(QList<RegisteredOp> &ops)
{
    ops.append(makeOp<&McpDispatcher::opMarketStatus>({
        .name = "market_status",
        .toolbox = "market",
        .when = "See what the marketplace offers before searching it",
        .description = "Whether this build has a marketplace and what it serves: {configured, offline, revision, features, "
                       "sources:[{id, kind, label, mediaKind, searchable, canResolve, categories (with children), providers?, sorts?}]}. "
                       "Sources are stock.<type> (video, photo, audio, music, greenscreen), drift-assets, sfx and "
                       "community.<kind> (effect, transition, audio-effect, look, theme, effect-template). "
                       "source:<id> returns that one source in full. layout:true adds pages:[{id, title, sections:[{id, type, "
                       "title, source}]}] so a section can be searched by its \"page/section\" name. refresh:true re-reads the "
                       "server's manifest first (waits up to 15 s).",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opMarketSearch>({
        .name = "market_search",
        .toolbox = "market",
        .when = "Find stock media, Drift assets, sounds or community add-ons",
        .description = "List one source, or run a section's own binding with section:\"page/section\" (its sort, category and "
                       "page size become defaults). Returns {source, items:[{id, title, kind, dur?, w?, h?, by?, tags, category?, "
                       "thumb, preview?, variants:n, installed}], next_cursor?, has_more, quota?, warnings?}. Omit q for the "
                       "featured listing. category, sort and period use the values market_status lists for the source; "
                       "provider \"*\" asks every provider; filters is a map of filter id to value. more:true fetches the next "
                       "page of the previous search of that source (earlier ids stay valid); cursor restarts from a returned "
                       "next_cursor. type is an alias for source:\"stock.<type>\". Blocks until the service answers. "
                       "A resolve-only source needs market_resolve. Errors rate_limited, app_too_old and quota_exceeded come back "
                       "as {ok:false, error, detail}.",
        .readOnly = true,
    }));
    ops.append(makeOp<&McpDispatcher::opMarketItem>({
        .name = "market_item",
        .toolbox = "market",
        .when = "Read one listing in full",
        .description = "One item fetched from the service: description, license, variants:[{id, label, w, h}], thumb, preview, "
                       "web_url, min_app_version, installed, install_state, extra. Use it to pick a variant for market_install.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opMarketResolve>({
        .name = "market_resolve",
        .toolbox = "market",
        .when = "Turn a pasted page URL into a listing",
        .description = "For sources that resolve links (YouTube-style) rather than search. Returns {item} with variants; pass its "
                       "source and id to market_install. Can take a while: blocks for wait seconds (default 90).",
        .readOnly = true,
    }));
    ops.append(makeOp<&McpDispatcher::opMarketPreview>({
        .name = "market_preview",
        .toolbox = "market",
        .when = "Look at a listing's thumbnail or preview",
        .description = "Fetches the item's thumbnail (what:thumb) or preview (what:preview), caches it under the app cache and "
                       "returns a downscaled JPEG as image content with meta {path, w, h, mime}. Video and audio previews return "
                       "meta {path, mime, dur} only, no image. image:false returns just the meta. Not batchable in apply: call it "
                       "directly.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opMarketInstall>({
        .name = "market_install",
        .toolbox = "market",
        .when = "Install a listing into the project or the app",
        .description = "Install an item: stock media, Drift assets and sounds land in the media bin; community items install as an "
                       "effect, theme, look or template; face props go to the face-prop library. Stock items SPEND the provider's "
                       "per-machine quota (see market_search quota). Not undoable. Without wait it returns {job} at once; with wait:<seconds> "
                       "(max 600) it blocks and returns {ok, job, result} where result is {asset} | {prop} | {effect} | {theme} | "
                       "{look} | {template}. A failed or cancelled install comes back {ok:false, error, detail, job}. variant is a "
                       "variant id from market_item; dir (stock only) is an absolute folder to save into. place:{at, track, new_track} "
                       "puts the asset on the timeline once installed (needs wait > 0 and a bin asset) and adds {clip, placed, "
                       "requested, reason?}; the placement is one undo step. An item that is still installing fails conflict.",
    }));
    ops.append(makeOp<&McpDispatcher::opMarketDownloads>({
        .name = "market_downloads",
        .toolbox = "market",
        .when = "Poll marketplace, add-on and update downloads",
        .description = "Every transfer the app runs: {active, jobs:[{id, kind, title, status, phase, progress, bytes, total, speed, "
                       "error?, error_code?, retryable, cancellable, result?}]}. kind is stock | community | drift-asset | sfx | "
                       "addon | update. status runs waiting -> queued/processing -> downloading -> importing/installing -> done, "
                       "or failed/cancelled. result carries the asset id or path once done. kind filters; clear:true forgets "
                       "finished jobs.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opMarketCancelDownload>({
        .name = "market_cancel_download",
        .toolbox = "market",
        .when = "Stop a running download",
        .description = "Cancel a running job of any kind by its id from market_downloads. Finished jobs fail conflict. Not undoable.",
        .destructive = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opMarketRetryDownload>({
        .name = "market_retry_download",
        .toolbox = "market",
        .when = "Retry a failed or cancelled download",
        .description = "Restart a failed or cancelled job of any kind by its id from market_downloads. Stock retries spend quota "
                       "again. Jobs that are not retryable fail conflict.",
    }));
    ops.append(makeOp<&McpDispatcher::opMarketOpen>({
        .name = "market_open",
        .toolbox = "market",
        .when = "Show the user a marketplace page",
        .description = "Ask the app window to open the Marketplace on a page (ids from market_status({layout:true})), on the "
                       "downloads tab (tab:\"downloads\"), or on one item's detail. Returns {opened:true} once requested; "
                       "a headless instance has no window to show it in.",
        .idempotent = true,
    }));
}

} // namespace drift::mcp
