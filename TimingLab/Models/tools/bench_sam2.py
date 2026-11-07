# Times each exported model under a provider. Usage: python -I bench_sam2.py <onnx dir> <provider> [frames]
import sys
import time

import numpy as np
import onnxruntime as ort

onnx_dir, provider = sys.argv[1], sys.argv[2]
frames = int(sys.argv[3]) if len(sys.argv) > 3 else 7
opts = ort.SessionOptions()
opts.graph_optimization_level = ort.GraphOptimizationLevel.ORT_ENABLE_ALL
if provider == "coreml":
    providers = [("CoreMLExecutionProvider", {"ModelFormat": "MLProgram", "MLComputeUnits": "ALL"}), "CPUExecutionProvider"]
elif provider == "coreml-gpu":
    providers = [("CoreMLExecutionProvider", {"ModelFormat": "MLProgram", "MLComputeUnits": "CPUAndGPU"}), "CPUExecutionProvider"]
else:
    providers = ["CPUExecutionProvider"]
rng = np.random.default_rng(0)
import os
SIZE = int(os.environ.get("SAM_SIZE", "1024")); FE = SIZE // 16
f = rng.standard_normal((1, 256, FE, FE), dtype=np.float32)
feeds = {
    "encoder": {"image": rng.random((1, 3, SIZE, SIZE), dtype=np.float32)},
    "decoder": {"features": f, "high0": rng.standard_normal((1, 32, FE * 4, FE * 4), dtype=np.float32),
                "high1": rng.standard_normal((1, 64, FE * 2, FE * 2), dtype=np.float32),
                "points": np.zeros((1, 1, 2), np.float32), "labels": -np.ones((1, 1), np.float32),
                "mask_input": np.zeros((1, 1, FE * 4, FE * 4), np.float32), "has_mask": np.zeros(1, np.float32),
                "with_memory": np.ones(1, np.float32)},
    "memory_attention": {"features": f, "memory": rng.standard_normal((frames, 64, FE, FE), dtype=np.float32),
                         "memory_slot": np.arange(frames, dtype=np.int64) % 7,
                         "pointers": rng.standard_normal((16, 256), dtype=np.float32),
                         "pointer_offsets": np.linspace(0, 1, 16).astype(np.float32)},
    "memory_encoder": {"features": f, "mask": rng.standard_normal((1, 1, FE * 4, FE * 4), dtype=np.float32),
                       "binarize": np.zeros(1, np.float32), "object_score": np.ones((1, 1), np.float32)},
}
only = sys.argv[4].split(",") if len(sys.argv) > 4 else list(feeds)
for name, feed in [(n, feeds[n]) for n in only]:
    t = time.perf_counter()
    s = ort.InferenceSession(f"{onnx_dir}/{name}.onnx", opts, providers=providers)
    load = time.perf_counter() - t
    s.run(None, feed)
    runs = []
    for _ in range(3):
        t = time.perf_counter()
        s.run(None, feed)
        runs.append((time.perf_counter() - t) * 1000)
    print(f"{provider} {name}: load {load:.1f}s, run {np.median(runs):.0f} ms")
