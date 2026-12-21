#pragma once

#include <juce_graphics/juce_graphics.h>
#include <array>
#include <vector>

// The masking brush's model of what a subject is: SAM 2.1 (Segment Anything
// 2.1, its base plus size; Meta, Apache-2.0), run by ONNX Runtime (Microsoft, MIT).
// Given clicks on a frame it outlines the thing clicked (a person, an animal,
// a car, a drawn character: anything), and it follows that thing from frame
// to frame by what it remembers of it (the frames painted, and the last few
// cut), so it knows the subject as a thing, not as a patch of colours.
//
// It runs on frames squeezed to 512 x 512 (SAM 2 is trained at 1024: at 512
// it is seven times quicker, and its masks agree with 1024's to within an
// IoU of about 0.9; the brush settles their edges on the picture's itself). Four models,
// exported from the released checkpoint by TimingLab/Models/tools:
// - encoder: a frame -> its features (and the decoder's finer ones);
// - decoder: features + points (+ a mask to refine) -> four masks (one
//   answer, and three: a part, more of it, the whole), how good each looks
//   (predicted IoU), a pointer to the object for each, and whether the
//   object is there at all;
// - memory_attention: a frame's features + the memories of frames cut
//   before + their object pointers -> the features with the object found;
// - memory_encoder: a frame's features + its mask -> its memory.
//
// The runtime (libonnxruntime.dylib in the app's Frameworks, onnxruntime.dll
// beside the program) and the models (SubjectModel/ in the app's Resources,
// beside the program on Windows) are loaded when masking first needs them:
// without them, masking falls back to its colour-and-motion tracking.
namespace Roto::Model
{
constexpr int side = 512;                    // The frames are squeezed to side x side.
constexpr int featureSide = side / 16;       // 32
constexpr int maskSide = side / 4;           // 128: its masks (as logits: > 0 is the subject).
constexpr int channels = 256, memoryChannels = 64;
constexpr int maskCount = 4;
constexpr int memoryFrames = 7;              // A frame recalls the frames painted and the last six (num_maskmem).
constexpr int pointerFrames = 16;            // ... and pointers of the last fifteen (max_obj_ptrs_in_encoder).
// On the Mac the encoder and memory_attention also run in Core ML (on the
// graphics processor: some four times quicker, and the processor left free),
// once Core ML has prepared them (half a minute the first time, kept in the
// cache folder after). Core ML needs fixed shapes: memory_attention_fixed
// takes up to this many memories and pointers (those not given are masked out).
constexpr int fixedMemories = 10, fixedPointers = 20;

// Whether the model is installed with the app (its files are there; quick,
// and does not load it).
bool installed();
// The bundled Mac runtime has a higher OS minimum than the editor.
bool platformSupported();
// Whether masking plans to use it: installed, and not known to fail (its
// runtime or a model that did not load). Quick, and does not load it; while
// it is loading, yes (once it is known not to run, plans made then use the
// colours and motion instead). Any thread.
bool usable();
// Starts loading it in the background (the first tracking or live cut
// would otherwise wait for it).
void prepare();
// Whether the model can run here (loads it the first time, so call it off
// the message thread). Any thread.
bool available();
// Why it cannot run ("" while that is not known: still loading). Quick, and
// does not load it. Any thread.
juce::String problem();
// Masking uses it when it can (the checks turn it off to test the tracking without it).
void setEnabled(bool enabled);
bool enabled();
// Whether Core ML runs it now (the Mac, once prepared). TIMINGLAB_MODEL_CPU=1 keeps it off.
bool accelerated();

// A frame's features.
struct Features
{
    std::vector<float> top;            // channels x featureSide^2
    std::vector<float> high0, high1;   // 32 x (featureSide * 4)^2, 64 x (featureSide * 2)^2
};
bool encode(const juce::Image& frame, Features& out);

using Logits = std::vector<float>; // maskSide x maskSide

struct Decoded
{
    std::array<Logits, maskCount> masks;
    std::array<float, maskCount> iou {};
    std::array<std::vector<float>, maskCount> pointers; // channels each
    float objectScore = 0.0f;                            // > 0: the object is in the frame.
};
// `features`: the frame's own (`conditioned` false) or memory_attention's;
// `points` in shares (0..1) of the frame, `labels` 1 (the subject) or 0 (not);
// none: tracking. `maskInput`: a mask to refine (logits), or null.
bool decode(const std::vector<float>& features, bool conditioned, const Features& frame, const std::vector<juce::Point<float>>& points,
            const std::vector<float>& labels, const Logits* maskInput, Decoded& out);

// A frame's memory (memoryChannels x featureSide^2) from its mask: `prompted`
// frames (painted) are remembered as cut exactly, the rest as likely.
bool remember(const Features& frame, const Logits& mask, bool prompted, float objectScore, std::vector<float>& memory);

struct Recalled
{
    const std::vector<float>* memory = nullptr;
    int slot = 0; // 6: a painted frame; 0..5: the frame before this one, ... six before.
};
struct Pointer
{
    const std::vector<float>* pointer = nullptr;
    float offset = 0.0f; // How many frames back it is, over 15.
};
bool condition(const Features& frame, const std::vector<Recalled>& memories, const std::vector<Pointer>& pointers,
               std::vector<float>& out);

// How sure a mask is of itself (SAM's stability score: its area at logit
// 0.05 over its area at -0.05).
float stability(const Logits& mask);
}
