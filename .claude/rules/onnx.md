---
paths:
  - "src/engine/ml/**"
---

# ONNX Runtime

- ONNX Runtime is dlopened, never linked (`src/engine/ml/runtime/`). The code is built with
  `ORT_API_MANUAL_INIT`, so nothing in `Ort::` may be used before `drift::ort::ensureLoaded()`
  succeeds. Get the env and memory info from `drift::ort::env()` / `cpuMemory()`. The loaded
  library is fixed for the life of the process.
- Some models must stay on the plain CPU provider unless the user picks an EP (RVM matting, restore
  models, Whisper with `ORT_DISABLE_ALL`). Don't switch them to shared session options without
  benchmarking, because WebGPU produced silently empty or wrong results.
- ML inference stays off the GUI thread.
