# Checks the exported SAM 2.1 tiny models: a photo prompted with a point, a
# video tracked with memory (as Timing Lab's tracker does it), and the time
# each model takes. SAM_SIZE: the size they were exported at (1024).
# Usage: python -I check_sam2.py <unused> <onnx dir> <images dir> <video frames dir> <out dir> [provider]
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import numpy as np
import onnxruntime as ort
from PIL import Image

checkpoint, onnx_dir, images_dir, frames_dir, out_dir = sys.argv[1:6]
provider = sys.argv[6] if len(sys.argv) > 6 else "CPUExecutionProvider"
os.makedirs(out_dir, exist_ok=True)

opts = ort.SessionOptions()
opts.graph_optimization_level = ort.GraphOptimizationLevel.ORT_ENABLE_ALL
providers = [provider, "CPUExecutionProvider"] if provider != "CPUExecutionProvider" else ["CPUExecutionProvider"]
sess = {n: ort.InferenceSession(f"{onnx_dir}/{n}.onnx", opts, providers=providers)
        for n in ["encoder", "decoder", "memory_attention", "memory_encoder"]}


SIZE = int(os.environ.get("SAM_SIZE", "1024"))
LOW = SIZE // 4


def load(path):
    img = Image.open(path).convert("RGB")
    w, h = img.size
    x = np.asarray(img.resize((SIZE, SIZE), Image.BICUBIC), dtype=np.float32) / 255.0
    return img, w, h, x.transpose(2, 0, 1)[None].copy()


def timed(name, feeds):
    t = time.perf_counter()
    out = sess[name].run(None, feeds)
    return out, (time.perf_counter() - t) * 1000.0


def encode(x):
    (f, h0, h1), ms = timed("encoder", {"image": x})
    return f, h0, h1, ms


def decode(f, h0, h1, points, labels, mask=None, with_memory=0.0):
    feeds = {"features": f, "high0": h0, "high1": h1,
             "points": np.asarray(points, np.float32).reshape(1, -1, 2),
             "labels": np.asarray(labels, np.float32).reshape(1, -1),
             "mask_input": mask if mask is not None else np.zeros((1, 1, LOW, LOW), np.float32),
             "has_mask": np.array([1.0 if mask is not None else 0.0], np.float32),
             "with_memory": np.array([with_memory], np.float32)}
    (masks, iou, ptrs, score), ms = timed("decoder", feeds)
    return masks[0], iou[0], ptrs[0], float(score.reshape(-1)[0]), ms


def overlay(img, logits, path, points=()):
    w, h = img.size
    m = Image.fromarray(((logits > 0) * 255).astype(np.uint8)).resize((w, h), Image.BILINEAR)
    m = np.asarray(m) > 127
    a = np.asarray(img).astype(np.float32)
    a[m] = a[m] * 0.45 + np.array([30, 144, 255]) * 0.55
    for (px, py) in points:
        x, y = int(px * w / SIZE), int(py * h / SIZE)
        a[max(0, y - 4):y + 5, max(0, x - 4):x + 5] = [255, 40, 40]
    Image.fromarray(a.clip(0, 255).astype(np.uint8)).save(path)


def stability(logits, delta=0.05):
    inter = (logits > delta).sum()
    union = (logits > -delta).sum()
    return inter / union if union > 0 else 1.0


def pick(masks, iou, multimask):
    if multimask:
        i = 1 + int(np.argmax(iou[1:]))
        return i, i
    if stability(masks[0]) >= 0.98:
        return 0, 0
    i = 1 + int(np.argmax(iou[1:]))
    return i, 0


img, w, h, x = load(f"{images_dir}/truck.jpg")
f, h0, h1, ms = encode(x)

# --- 2. A photo, one point ----------------------------------------------------------------------------------
pt = [500 * SIZE / w, 375 * SIZE / h]
masks, iou, ptrs, score, dms = decode(f, h0, h1, [pt], [1.0])
print("truck: ious", np.round(iou, 3), "object score", round(score, 2))
for k in range(4):
    overlay(img, masks[k], f"{out_dir}/truck_mask{k}.png", [pt])

# --- 3. A video, tracked with memory ----------------------------------------------------------------------
frames = sorted(os.listdir(frames_dir))[:60]
NUM_MASKMEM, MAX_PTRS = 7, 16
cond = {}      # frame -> (memory, ptr)
recent = {}    # frame -> (memory, ptr)
times = {"encoder": [], "memory_attention": [], "decoder": [], "memory_encoder": []}
n_frames = len(frames)
for idx, name in enumerate(frames):
    img, w, h, x = load(f"{frames_dir}/{name}")
    f, h0, h1, ems = encode(x)
    times["encoder"].append(ems)
    if idx == 0:
        pts = [[210 * SIZE / w, 350 * SIZE / h], [250 * SIZE / w, 220 * SIZE / h]]
        masks, iou, ptrs, score, dms = decode(f, h0, h1, pts, [1.0, 1.0])
        mi, pi = pick(masks, iou, False)
        logits, ptr, binarize = masks[mi], ptrs[pi], 1.0
    else:
        mems, slots, pl, offs = [], [], [], []
        for t, (m, p) in cond.items():
            mems.append(m); slots.append(NUM_MASKMEM - 0 - 1)
        for t_pos in range(1, NUM_MASKMEM):
            t_rel = NUM_MASKMEM - t_pos
            prev = idx - t_rel
            if prev in recent:
                mems.append(recent[prev][0]); slots.append(NUM_MASKMEM - t_pos - 1)
        t_diff_max = min(n_frames, MAX_PTRS) - 1
        for t, (m, p) in cond.items():
            if t <= idx:
                pl.append(p); offs.append((idx - t) / t_diff_max)
        for t_diff in range(1, min(n_frames, MAX_PTRS)):
            t = idx - t_diff
            if t < 0:
                break
            if t in recent:
                pl.append(recent[t][1]); offs.append(t_diff / t_diff_max)
        (conditioned,), ams = timed("memory_attention", {
            "features": f, "memory": np.concatenate(mems, 0), "memory_slot": np.asarray(slots, np.int64),
            "pointers": np.stack(pl, 0).astype(np.float32), "pointer_offsets": np.asarray(offs, np.float32)})
        times["memory_attention"].append(ams)
        masks, iou, ptrs, score, dms = decode(conditioned, h0, h1, [[0.0, 0.0]], [-1.0], with_memory=1.0)
        mi, pi = pick(masks, iou, True)
        logits, ptr, binarize = masks[mi], ptrs[pi], 0.0
    times["decoder"].append(dms)
    if score <= 0:
        logits = np.full_like(logits, -1024.0)
    (memory,), mms = timed("memory_encoder", {"features": f, "mask": logits[None, None].astype(np.float32),
                                              "binarize": np.array([binarize], np.float32),
                                              "object_score": np.array([[score]], np.float32)})
    times["memory_encoder"].append(mms)
    if idx == 0:
        cond[idx] = (memory, ptr)
    else:
        recent[idx] = (memory, ptr)
        recent.pop(idx - MAX_PTRS, None)
    np.save(f"{out_dir}/logits_{idx:03d}.npy", logits)
    if idx % 10 == 0 or idx == len(frames) - 1:
        overlay(img, logits, f"{out_dir}/bedroom_{idx:03d}.png")
        print(f"frame {idx}: area {(logits > 0).mean():.3f} score {score:.2f}")

for k, v in times.items():
    if v:
        print(f"{provider} {k}: median {np.median(v[1:] if len(v) > 1 else v):.0f} ms")
