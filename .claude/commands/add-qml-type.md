---
description: Expose a new C++ type (item, model or controller) to QML correctly
argument-hint: <class name and what it does>
---
Expose this C++ type to QML: $ARGUMENTS

1. Choose the kind:
   - Visual item (QQuickItem / QQuickPaintedItem), such as `KeyframeLanesItem`: goes in the
     matching `src/ui/<area>/` folder.
   - Controller for feature state: owned by `AppController` and exposed as a `CONSTANT`
     `Q_PROPERTY` on `EditorState`. See [Architecture rules](../../AGENTS.md#architecture-rules).
     Don't register it as a creatable type.
   - List model: a `QAbstractListModel` subclass that QML binds to. Never use JS arrays of objects.
2. Put the logic and state in C++ (`Q_PROPERTY` with NOTIFY, `Q_INVOKABLE` for actions). Keep
   heavy work off the GUI thread.
3. Add the sources to `CMakeLists.txt` in the matching list: UI items in `qt_add_executable(drift ...)`,
   app code in `target_sources(driftapp PRIVATE ...)`. A new `src/app` controller also goes in
   the `tst_mcp` source list in `tests/CMakeLists.txt`.
4. Register it explicitly in `src/app/main.cpp`, next to the other `qmlRegisterType<...>("Drift", 1, 0, "Name")`
   calls (use `qmlRegisterUncreatableType` for types QML must not create). `QML_ELEMENT` alone is
   not enough, because the Drift singletons are registered first and `qml_register_types_Drift()`
   never runs. Add the `#include` with a `src/`-relative path.
5. If the header uses `QML_ELEMENT` and lives in a dir that isn't in
   `target_include_directories(drift PRIVATE ...)`, add that dir there: qmltyperegistrar emits
   basename-only includes.
6. Use it from QML, then add a `<Name>_Preview.qml` fixture for the component that shows it, and
   check it with `/qml-preview` and `/smoke-load`. "X is not a type" means step 4 is missing.
7. Add a unit test for the C++ logic in the closest `tests/tst_*.cpp`, then `/build` and `/test`.
