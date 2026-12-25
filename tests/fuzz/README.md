# Fuzz targets

libFuzzer harnesses for the parsers that read untrusted bytes: the interchange readers (EDL, OTIO,
Kdenlive, Resolve/FCPXML, Premiere, MOGRT, Vegas, SRT/VTT), `ZipArchive`/`ZipEntries`, addon package
manifests, `.cube` LUTs, and the media repair MP4/MOV box walker and NAL carver. They need clang;
`-DDRIFT_FUZZ=ON` builds every library with ASan, UBSan and fuzzer coverage (see `cmake/DriftSanitizers.cmake`). Parsers that only take a path
get the input through one rewritten temp file, which is slower than a buffer entry point. Seeds are in
`corpus/<target>/`; the nightly CI job runs each target for 5 minutes. Run into a copy of the corpus,
because libFuzzer adds the inputs it finds to the directory you give it. The parsers don't use Skia, so
`-DDRIFT_WITH_SKIA=OFF` avoids needing an ASan Skia build (`SKIA_ASAN=1 third_party/build-skia.sh`).

```
cmake -B build-fuzz -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=RelWithDebInfo -DDRIFT_FUZZ=ON -DDRIFT_WITH_SKIA=OFF
cmake --build build-fuzz --target fuzzers -j "$(python3 scripts/dev/jobs.py)"
mkdir -p /tmp/corpus/edl && cp -r tests/fuzz/corpus/edl/. /tmp/corpus/edl
build-fuzz/tests/fuzz/fuzz_edl -max_total_time=60 /tmp/corpus/edl
build-fuzz/tests/fuzz/fuzz_edl crash-<hash>      # replay a reproducer
```
