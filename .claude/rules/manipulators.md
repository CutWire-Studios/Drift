---
paths:
  - "src/ui/manip/**"
  - "src/qml/components/manip/**"
---

# Manipulators

Manipulators (transform, crop, path, masks, gizmo) keep their logic in C++ in `src/ui/manip/`, with
thin QML in `src/qml/components/manip/`. Follow the modifiers convention: Shift constrains, Alt
works from the centre or breaks the tangent, Ctrl suspends snapping.
