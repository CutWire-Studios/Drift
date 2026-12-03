---
paths:
  - "src/core/project/**"
  - "src/engine/project/**"
---

# Project format

`Project::kCurrentVersion` is in `src/core/project/Project.h`. Bump it (with a migration on load)
when a change alters saved data. Bumping the format with a load-time migration is the accepted way
to change saved data; don't add other backward-compatibility layers. Parallel branches must agree
on who bumps it.
