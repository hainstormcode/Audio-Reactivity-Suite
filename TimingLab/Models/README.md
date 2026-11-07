# Timing Lab's masking model

`SubjectModel/` holds the masking brush's model: **SAM 2.1** (Segment Anything
Model 2.1, its base plus size, "Hiera-B+") by Meta, converted to four ONNX models that
Timing Lab runs with ONNX Runtime (`Source/SubjectModel.cpp`; how masking uses
them: TIMING_LAB.md, "The model").

| File | Size | What it does |
|---|---|---|
| `encoder.onnx.partaa`, `.partab` | 139 MB | a frame (512 x 512, RGB 0..1) -> its features, and the decoder's finer ones. Kept in two parts (GitHub takes no file over 100 MB); the build joins them into `encoder.onnx` (`CMakeLists.txt`), which ships whole |
| `decoder.onnx` | 10 MB | features + clicks (+ a mask to refine) -> four masks, their predicted IoU, an object pointer each, and whether the object is there |
| `memory_attention.onnx` | 13 MB | a frame's features + the memories and object pointers of frames cut before -> the features with the object found |
| `memory_attention_fixed.onnx` | 13 MB | the same with room for 10 memories and 20 pointers, those not given masked out (Core ML needs fixed shapes; the Mac runs it there) |
| `memory_encoder.onnx` | 3 MB | a frame's features + its mask -> its memory |

## Licence

SAM 2's code and its released checkpoints are under the **Apache License 2.0**
(`SubjectModel/LICENSE`, the licence text from Meta's repository; its README
licenses the checkpoints under it). Selling Timing Lab with them needs no fee:
the licence asks for its text and a notice of the changes made, which
`TimingLab/THIRD_PARTY_NOTICES.md` gives (shown in the app's Help >
Third-Party Notices). ONNX Runtime is MIT (the same notices). Neither has a
clause against commercial use. SAM 2's training data (SA-1B, SA-V) has terms
of its own, but nothing of it ships: only the trained weights, which Meta
licenses as above.

## How the files were made

From the released checkpoint `sam2.1_hiera_base_plus.pt`
(https://dl.fbaipublicfiles.com/segment_anything_2/092824/sam2.1_hiera_base_plus.pt,
SHA-256 `a2345aede8715ab1d5d31b4a509fb160c5a4af1970f199d9054ccfb746c004c5`; read with
`torch.load(..., weights_only=True)`, as data only), with the scripts in
`tools/` (Python 3, `torch`, `onnx`, `onnxruntime`, `numpy`, `pillow`):

- `sam2_tiny.py`: the SAM 2.1 network written out again, any of its four
  sizes (`SIZES`: the image encoder is all that differs; the size is read
  from the checkpoint's name) (from Meta's
  `sam2` code, Apache-2.0), its parameter names matching the checkpoint's so
  the weights load into it as plain data (every weight loads; only
  `mask_downsample`, for masks given as input in place of clicks, is unused).
  Its rotary attention is written with cosines and sines (ONNX has no
  complex numbers), and memories and pointers come in separately (any number
  of each).
- `export_sam2.py`: exports the four models (`SAM_SIZE=512`, the size the
  app uses; SAM 2 is trained at 1024, which is seven times slower on a
  processor: 0.3 s a frame against 2 s on an M3 Pro).
- `half_weights.py`: stores each model's weights at half precision with a
  cast back as it loads (ONNX Runtime folds the casts away, so it runs at
  full precision): half the size, the masks unchanged (IoU 0.9999).
- `check_sam2.py`: the exported models on a photo and a video (Meta's
  sample `truck.jpg` and `bedroom`), tracking with memory as the app does.
- `bench_sam2.py`: each model's time.

```
python -I tools/export_sam2.py sam2.1_hiera_base_plus.pt onnx512   # with SAM_SIZE=512 set
python -I tools/half_weights.py onnx512/encoder.onnx encoder.onnx   # and the other four, into SubjectModel/
split -b 90m encoder.onnx SubjectModel/encoder.onnx.part
```

The tiny size (`sam2.1_hiera_tiny.pt`, SHA-256
`7402e0d864fa82708a20fbd15bc84245c2f26dff0eb43a4b5b93452deb34be69`; a 55 MB
encoder, one file) shipped before base plus and is made the same way.
Base plus holds a subject together far better on the frames between painted
ones, for twice the encoding time.

On an M3 Pro at 512, on the processor: encoder 365 ms (tiny: 155-180),
memory attention 106-115 ms (seven memories, sixteen pointers), decoder
7 ms, memory encoder 14 ms. In Core ML (graphics processor): encoder 120 ms
(tiny: 45-60), the fixed memory attention 58 ms; the Mac app uses Core ML for
those two once it has prepared them (80 s the first time, 20 s after,
cached), the processor for
the rest and on Windows. Core ML cannot take the dynamic memory attention or
the decoder (it fails on their shapes), hence the fixed export.
