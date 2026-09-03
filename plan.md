# Implementation Plan: Lyric VST

## Objective
Build a professional CRT-styled lyric video generator plugin (VST3/AU) using JUCE, C++20, and FFmpeg.

## Core Technical Decisions
- **Graphics:** OpenGL 3.3+ for cross-platform shader compatibility. GLSL shaders for CRT effects.
- **Export:** Direct linking with `libavcodec`, `libavformat`, `libswscale` for frame-perfect offline rendering.
- **Build System:** CMake for managing JUCE and FFmpeg dependencies.
- **Data Model:** `juce::ValueTree` for state management, ensuring automation and undo/redo compatibility.

## Implementation Steps

### Phase 1: Project Setup & Core Data Model
1.  **Project Skeleton:** Create a CMake-based JUCE project.
2.  **LyricEvent Model:** Define `LyricEvent` (struct with `text`, `startTime`, `duration`, `index`).
3.  **LyricManager:** Logic for parsing lyrics into words, storing events, and querying the active word by time.
4.  **APVTS Setup:** Initialize all 30+ automatable parameters (Glow, Bloom, Warp, etc.).

### Phase 2: Audio Analysis Pipeline
1.  **Analyzer Class:** Implement a multi-band analyzer (Bass, Mid, Treble) using `juce::dsp::FFT`.
2.  **Smoothing:** Apply ballistics (attack/release) to spectral data for smooth visual reaction.
3.  **Routing:** Map analysis results to internal "reactive" variables used by the renderer.

### Phase 3: GPU Rendering Engine (The "CRT Look")
1.  **OpenGL Context:** Integrate `juce::OpenGLContext` into the editor.
2.  **Shader Pipeline:**
    - **Base Pass:** Render text using JUCE's `Graphics` or custom SDF font renderer to an FBO.
    - **Distortion Pass:** Apply horizontal warping, scanlines, and RGB shift.
    - **Post-Process Pass:** Bloom (multi-pass Gaussian blur) and analog noise.
3.  **Audio Integration:** Pass analysis data to shaders via uniforms.

### Phase 4: Lyric Timing Performance Logic
1.  **Recording Mode:** Implement logic to capture "Down Arrow" key presses during DAW playback.
2.  **Time Alignment:** Map key-press timestamps to the DAW's playhead position.
3.  **Timeline UI:** A scrollable view of lyric events with draggable start/end points.

### Phase 5: DAW-Coupled Video Export Engine (FFmpeg)
1.  **Arm Workflow:** Let the user choose video settings and arm the plugin before starting the DAW's normal offline bounce.
2.  **Host Integration:** Detect JUCE's non-realtime process mode and stream each audio block, DAW time, FFT levels, and automated visual parameters to a bounded worker queue.
3.  **Back-Pressure:** Slow the DAW bounce when necessary instead of requiring a separate real-time cache pass or retaining a full song in memory.
4.  **FFmpeg Pipeline:** Encode H.264 frames as blocks arrive, stream stereo PCM to a temporary WAV, then attach that audio to the requested MP4/MOV automatically.
5.  **Lifecycle:** Keep the exporter in the processor so arming/rendering survives an editor close and auto-finalizes after the host's offline stream ends.

### Phase 6: UI & Final Polish
1.  **Editor Layout:** Responsive card-based dark UI with a shared look-and-feel and clear workspace hierarchy.
2.  **Inspector:** Property panels for all visual settings.
3.  **Presets:** Simple XML-based preset system.

## Verification & Testing
- **Unit Tests:** For `LyricManager` (parsing, time lookups).
- **Integration Tests:** Verify audio analysis data matches input signals.
- **Stress Test:** Render 4K video at 60fps to verify export stability.
- **DAW Validation:** Test in Ableton Live, Logic Pro, and FL Studio for automation accuracy.
