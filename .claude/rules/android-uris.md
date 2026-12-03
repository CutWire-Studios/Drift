---
paths:
  - "src/engine/platform/**"
  - "src/app/bin/**"
  - "src/app/editor/**"
  - "src/app/online/addons/**"
  - "src/engine/encode/export/**"
---

# Android `content://` URIs

Don't trust `QFile` with `content://` URIs, because Qt re-encodes document ids. Use
`AndroidUri::openForRead/openForWrite` (`src/engine/platform/AndroidUri.h`).
