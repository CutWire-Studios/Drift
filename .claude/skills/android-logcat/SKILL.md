---
name: android-logcat
description: Find QML and native runtime errors on an Android device with adb logcat
argument-hint: [what "does nothing" or breaks on the device]
---
Debug on an Android device: $ARGUMENTS

QML runtime errors on Android (a JS TypeError, calling a signal with too few arguments) reach only
logcat. The build and desktop runs won't show them.

1. Check the device with `adb devices -l`. If it shows nothing or `unauthorized`, ask the user to
   connect the device and accept USB debugging.
2. Install the build under test (`scripts/build.sh <abi>`, then `scripts/deploy.sh <abi>`). The
   local package id defaults to `org.cutwire.drift.debug` (override with `DRIFT_ANDROID_PACKAGE_NAME`).
3. Clear the log, reproduce, and filter: `python3 scripts/dev/logcat_qml.py --clear` (it waits
   for Enter after you reproduce). Use `--follow` to stream matches live, `-s <serial>` when
   several devices are attached, and `--input <file>` for a saved logcat. It prints QML errors
   with their `src/qml/...:<line>` and native crash lines (`Fatal signal`, `F DEBUG` backtraces),
   and exits 1 if anything matched.
4. Fix each QML error at the `src/qml/...:<line>` the script prints.
   "Insufficient arguments" means a signal was called with fewer arguments than it declares.
5. Check the fix on the desktop with `/qml-preview` (`DemoPhone` for the phone UI), then on the
   device again. Don't call it fixed until `logcat_qml.py` is clean for that flow.
