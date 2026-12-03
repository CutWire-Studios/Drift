---
name: heaptrack
description: Profile memory leaks or growth in drift with heaptrack
argument-hint: <scenario, e.g. "reload project", "export", "playback with effects">
---
Find out whether drift leaks memory in this scenario, and where: $ARGUMENTS

1. Build: use a Debug build (`cmake -B build -DCMAKE_BUILD_TYPE=Debug` or `cmake --preset dev`)
   for full stacks. For realistic timing, use RelWithDebInfo. Either way, keep frame pointers and
   debug info. Build with `-j "$(python3 scripts/dev/jobs.py)"`. If `heaptrack` / `heaptrack_print` is
   missing, ask the user to install it.
2. Use a throwaway profile, so that crash markers and settings don't leak into the user's own:
   ```sh
   T=$(mktemp -d); mkdir -p "$T/config"; cp -r ~/.config/"CutWire Drift" "$T/config/"
   export XDG_DATA_HOME=$T/data XDG_CONFIG_HOME=$T/config XDG_CACHE_HOME=$T/cache
   ```
   Run with a real display, not `QT_QPA_PLATFORM=offscreen`, because GL paths matter.
3. Record two runs of the same scenario with different iteration counts (for example 3 and 25
   exports, or 10 and 150 project loads). Drive them the same way each time: by hand, or through
   the MCP HTTP endpoint (see docs/MCP.md).
   `heaptrack -o /tmp/ht/short build/drift [project.drift]`. heaptrack prints the `.zst` file it wrote.
   Watch RSS at the same time: `grep -E 'VmRSS|RssAnon' /proc/<pid>/status` every few seconds.
4. Analyse:
   ```sh
   heaptrack_print -f long.zst --print-leaks -n 20 -s 10 -a 0 -p 1 -T 0 > long.txt
   heaptrack_print -f long.zst -d short.zst --print-leaks -n 20 -s 10 -a 0 -p 0 -T 0 > diff.txt
   ```
   Group the results by the first `src/` frame in each backtrace. `heaptrack_gui long.zst` gives
   flame graphs.
5. Interpret:
   - A leak grows with the iteration count. Divide the diff by the extra iterations to get bytes per
     iteration. Constant "leaked at exit" entries are usually startup singletons and caches: the ML
     runtime singletons are leaked on purpose at exit, and theme and image-provider maps are filled once.
   - Memory that drops back when the app goes idle is retention (caches, allocator arenas), not a leak.
   - RSS that grows beyond the heaptrack heap is outside malloc: GPU driver mappings, thread
     arenas, FFmpeg buffers, or the QML JS heap. Check `/proc/<pid>/smaps_rollup` and look at QML
     JS state before suspecting C++.
6. Report each growing site with file:line, bytes per iteration, the evidence, and your confidence.
   Fix it only if asked, and verify the fix with the same two-run diff.
