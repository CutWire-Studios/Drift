---
paths:
  - "src/app/**/*.h"
  - "src/ui/**/*.h"
  - "src/app/QmlForeignTypes.h"
  - "src/app/main.cpp"
  - "CMakeLists.txt"
---

# Registering C++ types with QML

C++ types are registered by the `Drift` QML module (`qt_add_qml_module` in `CMakeLists.txt`), never
with `qmlRegister*` in `main.cpp`.

- Put `QML_ELEMENT` (or `QML_NAMED_ELEMENT(Name)`, plus `QML_UNCREATABLE("reason")` for types QML
  must not create) in the header of a class compiled into the `drift` target, and make sure the
  header is in the `drift` sources and its directory is in `target_include_directories(drift PRIVATE ...)`,
  because qmltyperegistrar emits basename-only includes.
- A class in a static library (`driftapp`, `driftsurfaces`) gets a `QML_FOREIGN` wrapper in
  `src/app/QmlForeignTypes.h` instead.
- An object `main()` owns and QML reaches by name is a singleton: add a
  `DRIFT_QML_INSTANCE_SINGLETON` line there and assign its `instance` in `main()` before the engine
  loads QML. A default-constructible singleton uses `QML_SINGLETON`; one that wraps an existing
  object needs `static T *create(QQmlEngine *, QJSEngine *)` returning that object with
  `QJSEngine::CppOwnership`. Put that `create` in a `QML_FOREIGN` wrapper if the type is
  default-constructible: Qt prefers the default constructor over the type's own `create`.
