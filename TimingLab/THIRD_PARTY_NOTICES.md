# Timing Lab: its own third-party notices

> **DRAFT FOR LEGAL REVIEW**, as the suite's notices above it are.

Besides the software in the suite's notices, Timing Lab includes the software
below: SAM 2 and ONNX Runtime for its masking brush, whisper.cpp and Whisper
for automatic subtitles. None is part of Lyric Video Maker or Audio Playground.
All are free for commercial use: selling Timing Lab needs no license fee for
any of them, only these notices and the license texts that follow them (shown
in Help > Third-Party Notices, and installed beside the app).

---

## SAM 2.1 (Segment Anything Model 2), base plus

- **What:** the masking brush's model of what a subject is: the trained
  weights of the released "SAM 2.1 Hiera base plus" checkpoint, converted to ONNX
  models (`SubjectModel/` in the app). They were changed in the conversion:
  exported at a working size of 512 x 512 (SAM 2 is trained at 1024), and
  stored at half precision. How, and with what: `TimingLab/Models/README.md`.
- **Copyright:** (c) Meta Platforms, Inc. and affiliates.
- **License:** Apache License 2.0; its full text follows these notices. SAM 2's
  README licenses its code and its model checkpoints under it.
- **Source:** https://github.com/facebookresearch/sam2

## ONNX Runtime 1.23.2

- **What:** the library that runs the model (`libonnxruntime.dylib` in the Mac
  app's Frameworks, `onnxruntime.dll` beside the Windows app), unmodified, as
  Microsoft releases it.
- **Copyright:** (c) Microsoft Corporation.
- **License:** MIT; its text follows, then its own third-party notices (the
  libraries built into it, under MIT, BSD, Apache-2.0 and like licenses).
  Among them is Eigen, under the Mozilla Public License 2.0, unmodified: its
  source is at https://gitlab.com/libeigen/eigen. **[VERIFY]**
- **Source:** https://github.com/microsoft/onnxruntime

## whisper.cpp 1.9.5 and OpenAI's Whisper "base" model

- **What:** automatic subtitles (Edit > Generate Subtitles for Selected Clip(s)). whisper.cpp and
  the ggml library it is built on are compiled into the app, unmodified; the
  model, OpenAI's Whisper "base" (multilingual) in whisper.cpp's file format,
  ships as `Whisper/ggml-base.bin` (in the Mac app's Resources, beside the
  Windows app). It runs on the computer: nothing is sent anywhere.
- **Copyright:** whisper.cpp and ggml (c) 2023-2026 The ggml authors; the
  Whisper model (c) 2022 OpenAI.
- **License:** MIT, both; whisper.cpp's license text follows. OpenAI released
  Whisper's code and weights under the MIT license.
- **Source:** https://github.com/ggml-org/whisper.cpp and
  https://github.com/openai/whisper
- **Code inside ggml from others** (compiled in, under its own notices):
  - YaRN rotary-embedding scaling (`ggml-cpu/ops.cpp`, `ggml-metal`): "MIT
    licensed. Copyright (c) 2023 Jeffrey Quesnelle and Bowen Peng." under the
    same MIT terms as whisper.cpp's license text that follows.
  - Vector maths adapted from Arm Limited's optimized-routines
    (`ggml-cpu/vec.h`, on Apple Silicon): (c) Arm Limited, MIT (that project
    is offered under MIT or Apache-2.0 with the LLVM exception). **[VERIFY]**

