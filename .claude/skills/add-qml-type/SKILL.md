---
name: add-qml-type
description: Expose a new C++ type (item, model or controller) to QML correctly
argument-hint: <class name and what it does>
---
Expose this C++ type to QML: $ARGUMENTS

1. Choose the kind:
   - Visual item (QQuickItem / QQuickPaintedItem), such as `KeyframeLanesItem`: goes in the
     matching `src/ui/<area>/` folder.
   - Controller for feature state: owned by `AppController` and exposed as a `CONSTANT`
     `Q_PROPERTY` on `EditorState`. See [Architecture rules](../../../AGENTS.md#architecture-rules).
     Don't register it as a creatable type.
   - List model: a `QAbstractListModel` subclass that QML binds to. Never use JS arrays of objects.
2. Put the logic and state in C++ (`Q_PROPERTY` with NOTIFY, `Q_INVOKABLE` for actions). Keep
   heavy work off the GUI thread.
3. Add the sources to `CMakeLists.txt` in the matching list: UI items in `qt_add_executable(drift ...)`,
   app code in `target_sources(driftapp PRIVATE ...)`. A new `src/app` controller also goes in
   the `tst_mcp` source list in `tests/CMakeLists.txt`.
4. Register it through the Drift QML module, not with `qmlRegister*` in `main.cpp`. Put `QML_ELEMENT`
   (or `QML_NAMED_ELEMENT(Name)`; add `QML_UNCREATABLE("reason")` for types QML must not create) in the
   class, with `#include <QtQml/qqmlregistration.h>`. For a class in a static library (`driftapp`,
   `driftsurfaces`) add a `QML_FOREIGN` wrapper to `src/app/QmlForeignTypes.h` instead. For an
   object `main()` owns, add a `DRIFT_QML_INSTANCE_SINGLETON(...)` line there and assign
   `qmlforeign::<Wrapper>::instance = &obj;` in `main()` before the engine loads QML.
5. Make sure the header is in the `drift` target's sources (`qt_add_executable(drift ...)` or
   `qt_add_qml_module(drift SOURCES ...)`) and its dir is in `target_include_directories(drift PRIVATE ...)`:
   qmltyperegistrar emits basename-only includes.
6. Use it from QML, then add a `<Name>_Preview.qml` fixture for the component that shows it, and
   check it with `/qml-preview` and `/smoke-load`. "X is not a type" means step 4 is missing.
7. Add a unit test for the C++ logic in the closest `tests/tst_*.cpp`, then `/build` and `/test`.
