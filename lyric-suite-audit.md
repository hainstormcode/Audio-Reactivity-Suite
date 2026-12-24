# Lyric suite code audit

**Revision**  `commercial` · `1cad273f3aad2178602464fc5b010349cddff176`  
**Products**  Lyric Video Maker, Audio Playground, and Timing Lab  
**Review scope**  User workflows from first launch through sharing, project and preset persistence, playback and rendering, media and model loading, export, native process execution, installers, and test coverage. Paths and line numbers refer to this revision. The repository was read-only. Test inputs, probes, and outputs were kept outside it.

## Release judgment

Hold a public release until a failed export preserves the previous video, unresolved songs survive a save, imported projects cannot request unbounded decoding or initiate unapproved network access, and Timing Lab can guarantee that the soundtrack it exports is ready. Also obtain a successful packaged MP4 export with verified picture and sound on each supported platform. This Mac run could not establish that baseline.

**Evidence labels.** *Reproduced* means the behavior occurred with disposable inputs. *Source-traced* identifies the production path and its trigger. *Artifact-verified* means a property was measured in the local binary. A platform-specific consequence remains conditional unless observed there.

## Ranked work and verification

The review covers the same application sources as `909bc69`, the common tip of `main` and `commercial` before repairs. Documentation changed between the audit and that sync. The original evidence and line numbers below describe the pre-fix code.

Work proceeds in rank order. Irrecoverable loss and unsafe loading come first, followed by output correctness, high-frequency editor work, resource use and smaller workflow issues. The ranking weighs severity, frequency, affected products and measured cost. Verification items V1–V3 remain release checks regardless of their position in the implementation queue. Run focused tests with each fix.

Numbers refer to the original findings. W and M refer to the workflow and maintenance sections, P to the performance follow-up and V to the verification record. Each status records the checks actually performed. Pending platform checks remain open. The sparse audio mixer measurement below did not justify a redesign.

| Rank | ID | Work | Reason | Status |
| ---: | --- | --- | --- | --- |
| 1 | 1 | Preserve the previous video on export failure or cancellation | Shared by all exports. Reproduced file loss. | Fixed. FileSafetyChecks and Mac exporter probe with simulated mux failure, empty output, cancellation and success passed. Real codecs still need V1. |
| 2 | 12 | Isolate project saves with unique, exclusively created staging files | Protect existing files and concurrent writers across all apps. | Fixed. All three project writers compiled. Round trip, overlapping writes, failed save and existing sibling passed. |
| 3 | 3 | Validate serialized project lengths and bound host state copies | Reject invalid state before allocation and keep the current session. | Fixed. FileSafetyChecks passed 256 JUCE round trips, malformed lengths and host size boundaries. Both loaders and all processor variants compiled. |
| 4 | 2 | Retain missing song references through save and recovery | Reproduced loss of the association after deferring a relink. | Fixed. All three Mac app checks passed offline save, recovery location, explicit removal and reconnection through either path. |
| 5 | 7 | Flush pending changes before New, Open and Quit | Close the window in which an edit can bypass the save prompt. | Fixed. Immediate parameter and project change tests passed in all three products. Foreground dialogs still need V2. |
| 6 | 8a | Retry failed autosaves without another edit | A transient write failure can leave no recovery copy. | Fixed. Blocked folder, failed write, unchanged retry and successful deduplication passed. |
| 7 | 8b | Preserve unreadable recovery copies | A failed recovery must survive the next timer tick and shutdown. | Fixed. Recovery simulation preserved old and failed copies across clean ticks, a later save and shutdown. All three Mac targets built. |
| 8 | 9 | Protect existing projects from the first-run demo | Empty lyrics do not prove that the snapshot bank is disposable. | Fixed. Mac library checks passed for pristine, customized and restored lyric-free projects. Audio Playground checks also passed. |
| 9 | 4 | Keep network media offline until explicitly approved | Avoid unintended access during import and automated discovery. | Fixed for project-supplied UNC paths. Mac tests passed for path classification, offline restore, saving and relinking. Native Windows and real shares untested. |
| 10 | 5 | Require prepared clip audio and final pitch before export | Do not silently drop audio or export the temporary speed preview. | Fixed. Mac tests passed for immediate export after import and speed edits, a settled stretched reader, failed extraction or pitch processing, and muted tracks. Pending work asks for a retry. |
| 11 | 6 | Handle paused bounces, explicit completion and warnings | Prevent silent truncation and false success messages. | Fixed. Standalone waits for explicit completion and rejects short input. Mac pause, timeout, short-input and encoded picture/audio checks passed using test-only software H.264/AAC. Native encoders and live hosts pending. |
| 12 | 11 | Resolve copied media by relative path and identity | Do not silently substitute footage from a different project. | Fixed. Timing Lab prefers the exact relative copy and checks file size and up to three 4 KiB samples. Moved legacy projects keep exact relative paths. Mac duplicate, conflict and missing-media tests passed. No basename guessing. |
| 13 | 10 | Provide a shareable copy without historical content | Keep deleted text and obsolete paths out of shared projects. | Fixed. Mac checks passed for both editions and Timing Lab project loading. Decoded copies exclude deleted text and history. Place the song, custom font and LUT beside the shared file. Ordinary saves retain undo. |
| 14 | M1 | Restrict Mac plug-in migration to the installed format and user | Avoid deleting unrelated installations under elevated privileges. | Fixed. Both unsigned packages built and all four component scripts were inspected. Disposable Mac fixtures passed for format, product, user, symlink and backup handling. No privileged installation was run. |
| 15 | M2 | Synchronize audio-device changes with export completion | Prevent concurrent configuration changes during playback restoration. | Fixed. All three Mac engines passed failed-arm and repeated device release, restart and export cancellation tests. Simulated devices only. Hardware and ThreadSanitizer checks remain pending. |
| 16 | P1 | Reduce project snapshot work on every clip edit | 49.55 ms per linked edit at the largest tested size. | Fixed. Same Mac probe before and after, 30 edits on 1,000 linked pairs. X edits fell from 35.20 to 0.13 ms and fades from 34.71 to 5.73 ms. Look, link, undo, placement, keyframe, project and preview checks passed. |
| 17 | P2 | Avoid rebuilding unchanged visualizer keys | 23.80 ms per cached lookup even while stopped. | Fixed. Mac test of 100 cached lookups on a stopped 1,000-clip timeline fell from 30.07 ms each to under 0.001 ms. Verified placement reuse, fade, gain, trim, speed, mute, solo, duration, song reload, extraction and stretch completion. |
| 18 | P3 | Cache export validation and media lookups | 18.92 ms of repeated I/O and lookup work per refresh. | Fixed. Mac fixture with 1,000 linked pairs indexed in 2.71 ms on open. Cached media-count refresh took under 0.001 ms, excluding painting. Background checks, shared paths, external removal, relinking and final validation passed. |
| 19 | P4 | Pause hidden previews | 15 of 15 hidden frames rendered in the probe. | Fixed. With playback active, 15 hidden timestamp updates produced zero new frames. Visibility restored one frame at the latest playhead. Mac frame-rate matching, export settings, project and preview regressions passed. |
| 20 | P6 | Batch multiline lyric edits | 114.21 ms for 1,000 additions, with a much cheaper single-sync control. | Fixed. Both lyric editors passed middle and end paste checks for selection, timing, marks, sections, IDs and single-step undo. A 1,000-line model insertion took 0.28 ms. Foreground keyboard focus still needs manual verification. |
| 21 | P5 | Coalesce superseded speed changes | Eight variants used 29.41 MB for one short trim. | Fixed. A 120 ms pause coalesces changes. The ten-second Mac fixture wrote one 3,555,664-byte speed variant for eight edits. Shared readers, removing a pending speed, pitch readiness and visualizer refresh passed. |
| 22 | M3 | Stream subtitle preparation and limit persistent audio caches | Large files create significant memory and disk pressure. | Fixed. Streamed input matched the continuous reference at five sample rates. Validation also exposed a Whisper crash with unusable Metal hardware. CPU fallback passed recorded speech, timing, cancellation and undo. File → Clear Clip Audio Cache on Quit waits for session shutdown. An isolated Mac cache test removed generated WAVs and kept originals, unrelated files, subfolders, partial files and symlinks. Standalone built. |
| 23 | P7 | Compact undo history and reduce save latency | 123.52 ms per save after 250 timing edits. | Fixed. A 300-line Mac probe with 250 timing edits cut mean save time from 145.3 to 17.7 ms over five saves and binary state from 8.52 to 0.98 MB. Standalone capture averaged 0.11 ms over 100 trials. Encoding and writing run on one background worker. Both app tests verified edits during writes, retry and cleanup. Host tests covered old projects, branches, eviction and invalid rows. Older apps open live lyrics but skip compact undo entries. |
| 24 | M4 | Measure and reduce visualizer lock contention | Assess real-time callback deadlines with the editor visible. | Partial. Bulk ring copies and preallocated destinations passed CreativeEffectsChecks, including wraparound. Mac 48 kHz simulation at 60 snapshots/s with full history showed no deadline misses before or after. The 99.9th percentile fell from 142 to 12 µs at 32 samples and 51 to 21 µs at 64. A physical device with a visible editor still needs testing. |
| 25 | M5 | Restrict Windows handles during encoder discovery and final mux | Use the same isolation as the main encoder. | Implemented. Discovery and final mux now use EncoderProcess and its Windows handle allowlist. Mac launcher tests passed for both output channels, silent mode and cancellation. Controlled mux failures preserved the previous video. Software-backed MP4 audio and video passed. The Windows event-inheritance regression test needs a native run. |
| 26 | M6 | Review and update the pinned FFmpeg build | Check upstream fixes, checksums and supported codecs. | Fixed. Reviewed changes to VideoToolbox, MOV, scaling and resampling. FFmpeg 7.1.6 matched the MacPorts SHA-256. Both Mac architectures built with the four required encoders and file/pipe protocols only. Twelve transparent MOV frames round-tripped exactly and remuxed. Native AAC and H.264 failed to initialize on both 7.1.2 and 7.1.6 here. See V1. |
| 27 | M7 | Enforce the supported Mac masking runtime version | Resolve the gap between the app and bundled ONNX minimum versions. | Fixed. Both runtime slices declare macOS 13.4. Earlier systems keep basic masking and receive an explanation before model loading. Updated installer and README. Mac model load, synthetic brush and subject effects checks passed, as did a forced unavailable-OS probe. Full tracking stopped at the H.264 fixture. Native pre-13.4 Mac untested. |
| 28 | M8 | Preserve or clearly flag unsupported Windows alpha imports | Avoid unexpectedly opaque video layers. | Implemented the warning option. Windows video imports and relinks explain that source transparency is lost, and media rows say Opaque video. Pictures use a separate decoder. Mac import, relink, PNG and JPEG checks passed. Windows UI and playback still need a native check. |
| 29 | W1 | Correct Timing Lab’s empty and silent export summaries | Count visualizer-only timelines and audible clip tracks. | Fixed. The checklist counts active visualizers and identifies clip audio, song, both or silence. Mac checks passed for visualizer-only, hidden and soloed tracks, zero gain, empty clips, mixed audio, export readiness and device changes. |
| 30 | W2 | Restore the playhead in song-free projects | Restore position even with video or clip audio alone. | Fixed. Restore now uses the loaded timeline duration before the first editor tick. Mac save and reopen tests recovered 6.125 s with video and 8.5 s with clip audio. Offline, negative, non-finite and past-end cases passed. |
| 31 | P8 | Skip verified neutral transparent pixel passes | 9.85 ms per 4K pass on the identity fixture. | Open |
| 32 | P9 | Avoid deep copies of cached text and shadow layers | Roughly 199 MB of array data for two full UHD layers. | Open |
| 33 | P10 | Cache normalized lyric lines in Timing Lab | 1.22 ms to rebuild context at the last of 1,000 cues. | Open |
| 34 | P11 | Index bulk clip-copy lookups | 15.93 ms to copy 1,000 clips. | Open |
| 35 | W3 | Explain the first visualizer action in Audio Playground | Guide new users when the default preview is empty. | Open |
| 36 | P12 | Avoid unused meter transforms and repeated loudness analysis | Smaller measured costs, with transform savings still unmeasured. | Open |
| 37 | V1 | Make encoder tests portable and verify packaged audio/video | MP4, transparent MOV, native Windows and a complete Mac pass remain release gates. | Open |
| 38 | V2 | Verify signed installers and foreground host workflows | Check installation, AU, VST3, offline bounce and reopening on supported systems. | Open |
| 39 | V3 | Recheck the Timing Lab paste assertion with complete fixtures | Resolve the inconclusive editor run before declaring a regression. | Open |

## Findings to fix first

| Priority | Finding and user impact | Evidence | Fix and acceptance check |
| --- | --- | --- | --- |
| High | **1. A failed replacement export deletes the previous video.** After the user confirms Replace, the final audio/video merge writes directly to that path. Failure cleanup then deletes it. The same cleanup runs on cancellation during the merge. | **Reproduced.** A verified, two-frame MOV existed before a Lyric Video Maker export. The merge failed, and after cleanup the destination was gone. The separate control copy survived. Shared exporter in `Core/VideoExporter.cpp:309`, `Core/VideoExporter.cpp:922` and `Core/VideoExporter.cpp:925`. File chooser in `Core/ExportPanel.cpp:783`. | Merge to a unique file alongside the destination. Validate and close it, then replace the destination atomically. A failed launch, failed merge, or cancellation must leave the original byte-for-byte intact. |
| High | **2. Saving after “Not now” forgets the missing song.** Open a project while its song or external drive is unavailable, defer relinking, then save another change. The project forgets both paths. Reconnecting the drive no longer restores the association. | **Reproduced in Lyric Video Maker.** A one-second WAV was saved into a project as a reference, moved, reported missing on open, and omitted on resave. Audio Playground shares the implementation. Timing Lab has the same logic. `Source/AppEngine.cpp:491`, `Source/AppEngine.cpp:519`, `Source/StandaloneApp.cpp:553`, `TimingLab/Source/AppEngine.cpp:893` and `TimingLab/Source/AppEngine.cpp:922`. | Track the unresolved song independently of the active reader. Preserve the reference through Save, Save As, and autosave. Only an explicit Remove Song should clear it. Reopen after reconnecting the original drive. |
| High | **3. A small imported project can request a very large memory allocation.** Both project readers pass the serialized state to JUCE before validating its declared decoded length. The file-size limit bounds bytes on disk. JUCE allocates the declared size before checking how much encoded content is present. Opening a project or importing its snapshots can exhaust memory or terminate the process, including the DAW for plug-in imports. | **Source-traced** through both readers and the matching JUCE 8.0.15 implementation. `Source/AppProject.cpp:40`, `TimingLab/Source/AppProject.cpp:40`, `Core/SafeFiles.h:16`, and JUCE `modules/juce_core/memory/juce_MemoryBlock.cpp:401`. The off-thread host-state copy also has no application-level cap at `Source/PluginProcessor.cpp:787`. | Check a bounded, nonnegative decoded length and its consistency with the encoded body before allocating. Apply a separate budget to host-supplied state before copying it. Return an error while preserving the open document. |
| High on Windows | **4. Opening a project can access a network share without consent.** Loaders check project-supplied song and asset paths. Timing Lab also collects path-looking values from arbitrary XML attributes and lists their parent folders before restoring the project. On Windows these operations can cause an outbound SMB connection and, depending on policy, an authentication attempt. | **Source-traced.** The network-path guard has no production callers. `Core/SafeFiles.h:81`, `Source/AppEngine.cpp:499`, `TimingLab/Source/AppProject.cpp:58`, `TimingLab/Source/AppProject.cpp:90` and `TimingLab/Source/AppProject.cpp:151`. The audit made no network-share connection. [Microsoft SMB authentication guidance](https://learn.microsoft.com/en-us/windows-server/storage/file-server/smb-ntlm-blocking) | Limit discovery to actual asset fields. Classify paths before checking existence or enumerating folders. Keep unavailable or unapproved assets offline until the user chooses to reconnect, including legitimate studio NAS media. |
| High | **5. Timing Lab can export missing audio or the wrong pitch.** “Use its audio” prepares a clip asynchronously. A speed edit also prepares a pitch-preserving version. Export immediately snapshots the current mix. It can omit a clip whose reader is pending, or use ordinary resampling for the entire export while a pitch-preserving version finishes. | **Source-traced.** `TimingLab/Source/ClipAudio.cpp:192`, `TimingLab/Source/ClipAudio.cpp:302`, `TimingLab/Source/ClipAudio.cpp:318` and `TimingLab/Source/AppEngine.cpp:807`. The render reuses this mix at `TimingLab/Source/AppEngine.cpp:834`. The checklist checks file existence at `TimingLab/Source/TimingEditor.cpp:2105`. | Expose preparation state for each included, audible clip. Wait to freeze the mix until preparation completes, or name the failed clips and offer an explicit choice. Check immediate export after import and speed changes against the settled preview. |
| High | **6. A shortened or incomplete export can say “Video ready.”** After four seconds without another audio block, the exporter treats the input as finished. If a host resumes while the video is being finalized, the exporter records a warning. If it resumes after completion, subsequent blocks are ignored. The main panel replaces even a recorded warning with a standard success message. A missing cutout can take the same warning path. | **Source-traced.** `Core/VideoExporter.h:237`, `Core/VideoExporter.cpp:69`, `Core/VideoExporter.cpp:87`, `Core/VideoExporter.cpp:223`, `Core/VideoExporter.cpp:329`, `Core/ExportPanel.cpp:938` and `TimingLab/Source/TimelineFrameSource.h:51`. | Show completion-with-warnings in the export panel. Use the explicit end signal for standalone rendering, and check the expected duration when available. Verify a paused host bounce and a render with an unavailable cutout. |

## Editing, recovery, and sharing

| Priority | Workflow and evidence | Suggested change |
| --- | --- | --- |
| High | **7. An immediate New, Open, or Quit can skip the save prompt.** Most edits set a pending flag. A four-hertz timer transfers that flag to the document. The explicit edit commit before destructive commands only marks changes it sees while committing the lyric field. A tempo or look change on a previously clean document can fall into the gap. **Source-traced**, including the equivalent Timing Lab flow. `Source/StandaloneApp.cpp:177`, `Source/StandaloneApp.cpp:251`, `Source/StandaloneApp.cpp:399`, `Source/StandaloneApp.cpp:490` and `TimingLab/Source/StandaloneApp.cpp:525`. | Flush pending editor and session revisions synchronously before asking whether a save is necessary. Check all three commands immediately after one change. |
| Medium | **8. A failed autosave suppresses the retry.** The revision is marked written before creating the directory or successfully saving. **Reproduced:** two eligible timer ticks at the same revision invoked the failing saver only once. Separately, a failed attempt to open a recovery copy drops the recovery flag. A routine clean-document tick can then delete that copy. The second path was source-traced. `Core/Autosave.h:28`, `Core/Autosave.h:33`, `Source/StandaloneApp.cpp:367` and `TimingLab/Source/StandaloneApp.cpp:400`. | Advance the saved revision on success, retry transient failures, and preserve an unreadable copy until the user explicitly discards it or has successfully recovered it. |
| Medium | **9. The first-run demo replaces a real snapshot bank.** On a fresh profile, a project with customized looks and zero lyric rows qualifies for the demo. **Reproduced:** the first snapshot changed from “Original working look” to “Tuff” and six demo lines appeared. This changes the loaded state and can reach disk on save. `Source/PluginEditor.cpp:635`, `Source/PluginEditor.cpp:2435` and `Source/LookLibrary.cpp:312`. | Offer a separate demo project or restrict automatic seeding to an explicitly new, pristine document. Preserve restored DAW sessions that happen to contain no lyrics. |
| Medium · privacy | **10. A shared project can contain deleted lyrics.** Regular Lyric Video Maker saves include the undo history, including old lyric text, snapshots, and historical custom font paths. **Reproduced:** a saved project with zero visible lyrics still contained the test line in its serialized history. `Source/AppProject.cpp:65`, `Source/PluginProcessor.cpp:750` and `Source/PluginProcessor.cpp:763`. | Provide a clearly labeled shareable copy containing current content and project-relative assets. Preserve undo in working sessions and verify that a removed marker is absent from the shared copy. |
| Medium | **11. A copied Timing Lab project can open media from the wrong folder.** A still-valid absolute video path wins over the relative copy. When both paths fail, the first matching basename within the search depth wins without checking identity. A duplicated project can silently combine a local song with footage from the old location. **Source-traced.** `TimingLab/Source/TimingProject.cpp:1974`, `TimingLab/Source/TimingProject.cpp:1986` and `TimingLab/Source/TimingProject.cpp:2001`. | Prefer a matching relative copy, as the song loader does. Use stored identity information or let the user resolve ambiguous names. Check with two copies of a project and same-named, visually distinct clips. |
| Medium | **12. Project saves share a predictable staging filename.** Both project writers use the destination name plus `.saving`. A pre-existing sibling at that name can be overwritten or removed. Concurrent writers to the same destination can also interfere with one another’s temporary file. **Source-traced.** `Source/AppProject.cpp:72` and `TimingLab/Source/AppProject.cpp:114`. | Give each save an exclusively created sibling until the final replacement. Verify that a pre-existing sibling survives both a successful and a failed save. |

### Smaller workflow discrepancies

- **Timing Lab’s export checklist misdescribes valid timelines.** A visualizer-only timeline can be labeled empty. A project with audio clips and no master song can be labeled silent even though the render mixes those tracks. Build the summary from the same enabled, timed sources the renderer uses. `TimingLab/Source/TimingEditor.cpp:2113`, `TimingLab/Source/TimingEditor.cpp:2145` and `TimingLab/Source/AppEngine.cpp:834`.
- **A song-free Timing Lab project loses its saved playhead position on open.** The save includes the position, but the restore returns from a no-song branch before applying it. This affects editing sessions built around video or clip audio. `TimingLab/Source/AppEngine.cpp:887`, `TimingLab/Source/AppEngine.cpp:916` and `TimingLab/Source/AppEngine.cpp:924`.
- **Audio Playground gives a new user little direction on the preview itself.** Its defaults enable no visualizers and the Lyric Video Maker demo is edition-specific. A prompt to choose a visualizer on the empty preview would explain the first action while the user is looking at it. `Core/StartupDefaults.h:36`, `Source/PluginEditor.cpp:631` and `Source/PluginEditor.cpp:2822`.

## Platform, performance, and security maintenance

| Area | Observation and recommended action |
| --- | --- |
| Mac installer migration · medium | Both the AU and VST3 component packages run a cleanup script that removes matching legacy plug-ins of both formats. Installing just one format can remove the old copy of the other without replacing it. The privileged script also recursively deletes paths under a user-writable plug-in directory after checking their identifiers. Scope each migration to the selected component and perform per-user cleanup as that user. **Source-traced.** `installer/mac/build-installers.sh:173`, `installer/mac/build-installers.sh:186` and `installer/mac/build-installers.sh:197`. |
| Mac masking compatibility · medium | **Artifact-verified.** The Timing Lab app and installer declare macOS 11.0, but the bundled ONNX Runtime declares 13.4 for both architectures. Model-assisted masking loads that library on demand. Its availability on 11.0–13.3 is unverified. Align the runtime with the advertised target or state and enforce the feature-specific minimum. `installer/mac/build-timinglab-installer.sh:27` and `TimingLab/Source/SubjectModel.cpp:212`. |
| Windows video import · medium | The decoder requests RGB32, treats the fourth byte as padding, and sets every output alpha byte to 255. Source transparency cannot survive this path. Check a supported transparent clip over a colored layer and expose the limitation or support an alpha-preserving decode path. **Source-traced.** `TimingLab/Source/VideoDecoderWindows.cpp:239` and `TimingLab/Source/VideoDecoderWindows.cpp:325`. |
| Device changes during export · medium | The audio-device preparation path writes plain sample-rate and block-size fields. Export completion reads them on a worker before restoring playback. A device change can overlap these accesses. Publish a coherent configuration or serialize changes and restoration. **Source-traced.** `Source/AppEngine.cpp:292`, `Source/AppEngine.cpp:450`, `TimingLab/Source/AppEngine.cpp:567` and `TimingLab/Source/AppEngine.cpp:852`. |
| Live audio latency · measurement needed | The audio callback and visualizer snapshot take the same spin lock. Snapshot copies stereo scope buffers and up to 36,000 history entries while holding it. Measure deadline misses with a visible editor and a 32- or 64-sample device buffer. Move snapshot copies off the callback’s lock if they exceed the budget. `Core/AudioVisual.cpp:80`, `Core/AudioVisual.cpp:139` and `Core/AudioVisual.h:72`. |
| Long media and disk use · medium | Subtitle preparation retains both source-rate and 16 kHz mono float arrays. For an hour at 48 kHz these arrays alone require about 879 MiB before transcription. The three-hour reserve is an allocation hint. Clip audio also writes extracted WAVs and per-speed variants to persistent storage. Stream resampling and give the cache a size limit or a clear-cache action. `TimingLab/Source/Subtitles.cpp:206`, `TimingLab/Source/Subtitles.cpp:224`, `TimingLab/Source/ClipAudio.cpp:28` and `TimingLab/Source/ClipAudio.cpp:82`. |
| Windows child processes · hardening | The primary encoder uses a restricted handle list. Encoder discovery and the final audio/video merge use JUCE’s general child-process launcher, which enables inheritance of inheritable handles on Windows. Bring both under the restricted launcher. Actual inherited resources depend on the host. `Core/EncoderProcess.cpp:146`, `Core/VideoExporter.cpp:504` and `Core/VideoExporter.cpp:924`. |
| Dependency maintenance | The Mac script pins FFmpeg 7.1.2. Upstream lists 7.1.6 for this branch. Review the intervening fixes against the enabled codecs, then test a checksum-pinned update. The version gap alone does not establish an exploitable defect. `build-mac.sh:50`. [FFmpeg releases](https://ffmpeg.org/download.html) |
| Release signing and test portability | The raw local three apps and four plug-in bundles did not pass strict code-signature verification. The packaging scripts sign staged copies, and a final signed installer was unavailable for verification. Windows test coverage is also weakened by Apple-specific encoder assertions and a Mac temporary path in tests registered cross-platform. Verify distributed installers and run native test configurations on both operating systems. `installer/mac/build-installers.sh:145`, `installer/mac/build-timinglab-installer.sh:65`, `Tests/AppChecks.cpp:358`, `Tests/ExporterSmoke.cpp:82` and `CMakeLists.txt:402`. |

Existing safeguards worth retaining include size and document-type checks for project XML, bounded decompression of imported look banks, preset path containment, argument-based encoder invocation, a checksum-pinned Mac helper built with networking disabled, and local subtitle inference. These measures protect specific paths. The project-loading and network-access findings above occur at separate boundaries. `Core/SafeFiles.h:19`, `Source/LookLibrary.cpp:190`, `Core/VideoExporter.cpp:760`, `build-mac.sh:65`, `build-mac.sh:104` and `TimingLab/Source/Subtitles.cpp:273`.

## Verification record

| Check | Result and interpretation |
| --- | --- |
| Five focused workflow checks | Reproduced replacement-video deletion, loss of the unresolved song reference, a skipped autosave retry, first-run replacement of a custom snapshot bank, and a deleted lyric surviving in saved undo history. Used disposable local files and synthetic text. |
| Lyric Video Maker and Audio Playground automated tests | **8 of 21 selected CTest cases passed.** Passing cases covered audio analysis, Audio Playground behavior, the look library, hosted undo, preset blending, both randomized render checks, and creative effects. Eleven failures reached the Mac H.264 encoder, one transparent export failed while attaching audio, and one interaction case lacked foreground keyboard focus. |
| Independent codec check | The bundled helper also failed to create an H.264 compression session on two synthetic frames, returning `-12908`. A software QuickTime Animation control produced a valid two-frame MOV. This isolates a failure outside the application UI. It leaves the local MP4 and final audio export paths unverified on a normal desktop. |
| Timing Lab | The full run passed early project, timeline, compositing and masking checks, then stopped opening an H.264 fixture. Focused checks passed for ordinary autosave, Quick Start, export preferences, frame rate, preview invalidation, font selection, and invalid numeric fields. Clip-audio and subtitle checks hit media-read failures. A focused editor run also failed a paste-position assertion and lacked the full run’s generated fixture. Rerun that assertion in the full fixture environment before treating it as a product regression. |
| Packaged VST3 host checks | Both plug-ins passed two rounds each at 22.05 and 88.2 kHz with repeated editor reopening and state restoration. Lyric Video Maker processed 602,495 blocks and Audio Playground 624,215, totaling **1,226,710 blocks** and **48 state round trips**. One Audio Playground block took 18.67 ms. The normal-priority harness is insufficient to attribute it or certify low-latency live use. |
| Coverage limits | Runtime evidence is from the existing Mac builds and disposable probes. A clean source rebuild, real Windows session, AU host validation, foreground REAPER/Ableton workflow, signed installer test, and complete end-to-end codec pass remain unverified. The security findings are based on defensive source and dependency review. No hostile inputs or remote authentication tests were needed. |

## Release acceptance

1. A user can cancel or fail a replacement export at any stage and still play the exact prior file.
2. An offline song survives save and recovery. An immediate edit followed by New, Open, or Quit prompts correctly. Temporary storage failures retry autosave, and failed recovery preserves the copy.
3. Opening or importing an untrusted project stays within a defined memory budget and only accesses approved network assets. A shared copy contains only the intended current material.
4. A Timing Lab export begun immediately after a clip or speed change has the same sound and pitch as the prepared preview. The UI accurately reports truncated video and missing visual content.
5. A signed Mac installation and a Windows installation each complete a standalone MP4 with audio and a transparent MOV in the supported configuration. Check decoded frame count, duration, and audio content. In a foreground DAW, repeat the supported offline-bounce workflow with the installed plug-in and reopen the saved session.

## Performance follow-up

**Revision**  `commercial` · `1cad273`  
**Scope**  Twelve additional findings from the December 12, 2026 performance review. All proposed changes remain open. The release blockers above still take precedence.

At 30 Hz the editor has **33.3 ms between updates**. In the largest test, moving one clip and retrieving the new snapshot took 49.55 ms. Even with playback stopped, asking for a cached visualizer frame took 23.80 ms in a separate test. These measurements cover different workloads and should be evaluated independently.

### Editing and preview in Timing Lab

#### P1. Moving one clip rebuilds unrelated project data

**High priority** · `TimingLab/Source/TimingProject.cpp:1724` · `TimingLab/Source/TimingProject.cpp:1817` · `TimingLab/Source/TimingLooks.h:254`

An edit invalidates the project snapshot. Rebuilding it reads look settings, keyframes and placement across the project. Each linked partner also triggers a linear clip search. Even a valid look node with no overrides incurs 275 control lookups.

Each sample changed the first video's X position and fetched the next snapshot. Each video had distinct media. The last two columns contain the same number of audio clips, one per video.

| Video clips | Video only | With linked audio | Same audio unlinked |
| ---: | ---: | ---: | ---: |
| 50 | 2.09 ms | 1.73 ms | 1.51 ms |
| 100 | 2.92 ms | 3.06 ms | 3.04 ms |
| 250 | 6.41 ms | 8.24 ms | 6.94 ms |
| 500 | 13.17 ms | 18.23 ms | 14.22 ms |
| 1,000 | 26.83 ms | **49.55 ms** | 31.65 ms |

In isolation, 1,000 empty look reads took 22.87 ms. The existing missing-node shortcut returned the same defaults in 0.013 ms. The savings in a complete rebuild remain to be measured.

**Fix and check.** Return the base look for an empty node, index clip IDs once and reuse unchanged layers. Compare snapshots before and after the change for inherited looks, font-only overrides, broken links, untimed lyrics and undo/redo.

#### P2. A stopped visualizer still scans the audio timeline

**High priority** · `TimingLab/Source/TimingEditor.cpp:942` · `TimingLab/Source/AppEngine.cpp:169` · `TimingLab/Source/AppEngine.cpp:206` · `TimingLab/Source/TimelineVisuals.cpp:163`

At each 30 Hz preview update, the engine constructs a string containing media paths, timings, gains, fades, speeds and readiness for every audible clip. The cache comparison happens afterward. Purely visual edits can also cause the editor to resubmit the audio timeline.

| Audio clips | 1 | 100 | 500 | 1,000 |
| --- | ---: | ---: | ---: | ---: |
| Cached frame lookup | 0.0026 ms | 0.40 ms | 6.15 ms | **23.80 ms** |

Analysis had completed, the playhead stayed at 0.05 seconds and each call returned the same frame pointer. The largest lookup consumed about 71% of one UI update interval.

**Fix and check.** Track an audio-specific revision. A stationary preview and a visual placement change should avoid scanning clips. Changes to the song, sample rate, duration, trim, gain, fades, mute, solo, speed or media readiness must still refresh analysis, including when a background job finishes while stopped.

#### P3. The export checklist repeats media and filesystem searches

**High priority** · `TimingLab/Source/TimingEditor.cpp:878` · `TimingLab/Source/TimingEditor.cpp:2093` · `TimingLab/Source/TimingEditor.cpp:2106` · `TimingLab/Source/TimingProject.cpp:118`

While the export page is open, every timer update looks up media by scanning the list and checks file existence per video and audio clip. A video and its associated audio can check the same file twice.

| Distinct local media files | 100 | 250 | 500 | 1,000 |
| --- | ---: | ---: | ---: | ---: |
| Video only | 0.29 ms | 0.81 ms | 2.27 ms | 9.26 ms |
| Video and matching audio | 0.48 ms | 1.55 ms | 4.72 ms | **18.92 ms** |

This measured the lookup and existence loop on local placeholder files without decoding. At 1,000 pairs, 2,000 existence checks per refresh would mean 60,000 checks per second if the full timer cadence were sustained.

**Fix and check.** Index media IDs, check unique paths asynchronously on opening or relinking, and revalidate before export. Keep progress updates independent. Test external removal, shared sources and relinking, and preserve the missing-clip count.

#### P4. The hidden preview keeps rendering

**High priority** · `TimingLab/Source/TimingEditor.cpp:540` · `TimingLab/Source/TimingEditor.cpp:861` · `TimingLab/Source/TimingPreview.cpp:258`

Opening the export page hides the preview while the timer continues feeding it. A hidden 960 × 540 preview at half quality with one text cue received 15 changed timestamps about 33 ms apart. It drew **15 of 15 frames** and recorded **135.9 ms** of cumulative worker time. The effect on encoder throughput remains unmeasured.

**Fix and check.** Stop submitting hidden preview jobs, keep export frame-rate matching active and refresh once on return. After outstanding work finishes, the hidden frame counter should stay flat. The first visible frame should match the playhead.

#### P5. Intermediate speed settings produce full-length audio files

**High priority** · `TimingLab/Source/LayerTimeline.cpp:2636` · `TimingLab/Source/ClipAudio.cpp:94` · `TimingLab/Source/ClipAudio.cpp:181` · `TimingLab/Source/ClipAudio.cpp:212`

The mixer deduplicates identical speeds but queues each distinct speed on one worker. Stretching processes the whole source even for a short trim. Moving to a new speed leaves earlier jobs running or queued.

A 10-second stereo WAV at 48 kHz was trimmed to seconds 3.0 through 3.5. Eight mixer updates from 1.01× to 1.08×, with about 15 ms of dispatch time between them, created eight files totaling **29.41 MB**. The final setting needed **3.56 MB**. The remaining 25.86 MB served intermediate settings unless reused later.

**Fix and check.** Use temporary resampling during a drag. Start the final stretch on release or after a short pause and cancel obsolete jobs once no clip or export references them. Test two clips sharing a source at different speeds. An immediate export must use the final pitch and speed, as required by finding 5.

### Lyrics and project storage

#### P6. Multiline paste rebuilds the script per line

**High priority** · `Core/LyricLineEditor.cpp:710` · `Core/LyricLineEditor.cpp:799` · `Core/LyricManager.cpp:153` · `Core/LyricManager.cpp:181`

Lyric Video Maker and Timing Lab group paste notifications into one edit, but each insertion still reindexes every event and reconstructs the state tree. Appending lines this way produces quadratic work.

| Lines added | 100 | 250 | 500 | 1,000 |
| --- | ---: | ---: | ---: | ---: |
| Current per-line additions | 2.12 ms | 9.51 ms | 28.38 ms | **114.21 ms** |
| Build events and synchronize once | 0.067 ms | 0.070 ms | 0.128 ms | **0.243 ms** |

The control isolated model updates. It excluded widget construction, host callbacks and full undo handling.

**Fix and check.** Insert a block of events, reindex once and publish once. Paste at the end and in the middle of a timed script. Verify existing timestamps, marks, sections, selected row, keyboard focus and single-step undo.

#### P7. Undo history increases state size and save latency

**High priority** · `Source/PluginProcessor.cpp:722` · `Source/PluginProcessor.cpp:750` · `Source/AppProject.cpp:66` · `Source/StandaloneApp.cpp:494`

Lyric Video Maker shares unchanged trees, but each distinct timing revision adds a complete script tree to the serialized undo pool. Serialization holds the content lock. Standalone autosave invokes the save operation synchronously from its timer.

| Timing edits on the same 300 lines | Processor state | State serialization | Local save including serialization |
| ---: | ---: | ---: | ---: |
| 0 | 96,187 bytes | 1.35 ms | 2.33 ms |
| 25 | 850,968 bytes | 8.35 ms | 14.06 ms |
| 100 | 3,117,267 bytes | 30.38 ms | 50.00 ms |
| 250 | **7,666,992 bytes** | **76.47 ms** | **123.52 ms** |

The size column measures binary processor state before XML and Base64 encoding. The save used the processor-only overload, excluding optional engine session data.

**Fix and check.** Store changed rows or incremental revisions with periodic checkpoints. For standalone autosave, capture a consistent snapshot and move encoding and writing off the UI thread. Preserve the DAW's synchronous state contract, compatibility with existing projects, atomic replacement and undo/redo on reopen. Verify edits made during a save and the sharing requirement in finding 10.

### Rendering, clipboard and audio analysis

| Finding | Evidence | Fix and acceptance check |
| --- | --- | --- |
| **P8. Neutral effects still process every pixel** · Medium | Timing Lab's final pass took **3.88 ms at 1080p** and **9.85 ms at 3840 × 2160** with four threads requested. A transparent design with neutral camera, tint, light leak, vignette, bars and grade returned byte-identical pixels on the test image. `TimingLab/Source/TimingRender.cpp:935` | Bypass only when effective settings guarantee unchanged output. Compare pixels across alpha edges, opaque backgrounds, transforms, grading and letterboxing before enabling the shortcut. |
| **P9. A text cache hit copies large buffers** · Medium | Lyric Video Maker copies eligible cached plain text and its optional shadow. Two full 3840 × 2160 RGB float layers contain **199 MB** of data. Two buffer assignments took **0.95–0.97 ms at 1080p** and **4.12–4.67 ms at 4K** across two runs. `Core/LookRenderer.cpp:323` and `Core/RenderKit.h:121` | Share immutable cached layers with read-only consumers. Copy before mutation. Test shadows, font changes, resizing, transitions and simultaneous plug-in instances. |
| **P10. Lyric normalization repeats every frame** · Medium | Timing Lab recomputes normalized earlier lines when checking repetitions. At cue 1,000, context construction took **1.22 ms** per frame versus **0.0274 ms** with normalized lines prepared in advance. `TimingLab/Source/TimingRender.cpp:656` and `Core/LyricRenderContext.h:97` | Reuse the approach in `Source/LyricFrameSource.h:42`. Cache normalized lines per script revision and static context per cue. Keep beat, drops and time dynamic. Verify equal start times, repetitions, transitions and backward seeks. |
| **P11. Copying clips repeats searches** · Medium | Timing Lab repeatedly looks up clips, media and snapshot durations, including durations later overridden by explicit end times. Copying 100, 250, 500 and 1,000 videos took **0.17, 0.84, 3.62 and 15.93 ms**. `TimingLab/Source/TimingProject.cpp:541` | Reuse ID indexes and read explicit ends first. Verify ordering, gaps, linked audio and the special duration of the final open-ended lyric. |
| **P12. Audio displays compute unused results** · Low | Shared visual snapshots reconstruct loudness windows and both gates even for spectrum-only use. At 5 seconds, 3 minutes, 15 minutes and 1 hour of history, snapshots took **3.9, 20.1, 69.6 and 254.5 µs**. Source inspection also found a separate 2,048-point meter transform per channel, about 47 transforms per second at stereo 48 kHz. Timing Lab reads the other, reactive levels. `Core/AudioVisual.cpp:179`, `Core/AudioAnalyzer.cpp:66` and `TimingLab/Source/TimingEditor.cpp:876` | Refresh loudness only when another 100 ms energy block arrives and a display needs it. Enable separate meter transforms only for active consumers. Check channel changes, seeking and history rollover. CPU savings from disabling those transforms remain unmeasured. |

### Optimization order and verification

1. Start with the empty-look shortcut in P1, hidden preview in P4, bulk insert in P6 and checklist caching in P3. These changes have narrow boundaries and directly measurable results.
2. Address audio invalidation in P2, shared indexes in P1 and P11, and speed-job cancellation in P5. Then compare save and rendering costs for P7 through P10. Keep P12 behind the larger measured costs.
3. Repeat identical projects before and after each change. Record median and 95th-percentile UI update time during dragging, idle CPU while stopped, bytes written per speed adjustment, save latency and total export time. Compare pixels, audio sync, undo and recovery.

**Lower priority for sparse timelines.** In `TimingLab/Source/ClipAudio.cpp:372`, mixing a 64-sample stereo block at 48 kHz with one audible clip took 0.21–0.23 µs with one clip and 0.62–0.66 µs with 1,000 clips. Profile dense overlaps and cold storage separately before redesigning the mixer.

**Measurement limits.** Temporary C++ drivers used the existing macOS arm64 release objects and JUCE code with `-O3 -DNDEBUG`. Synthetic fixtures and benchmark programs stayed outside the checkout. Timings used a monotonic clock, a warm-up and usually five measured trials per median. State and saves used three trials, pixel passes and buffer copies nine, and visual history seven batches of 50 calls. The speed and hidden-preview tests counted work over input sequences. These measurements isolate specific routines. They do not establish end-to-end GUI latency, DAW behavior, export throughput or expected speedups after a fix.
