#include "ClipAudio.h"
#include "SongDecoder.h"
#import <AVFoundation/AVFoundation.h>
#include <vector>

// A video file's sound on the Mac: AVFoundation reads its first audio track
// as 32-bit float stereo at 48 kHz (it converts whatever the file holds).
namespace ClipAudio
{
juce::Result extractToWav(const juce::File& video, const juce::File& wav)
{
    @autoreleasepool
    {
        NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:video.getFullPathName().toRawUTF8()]];
        AVURLAsset* asset = [AVURLAsset URLAssetWithURL:url options:nil];
        NSArray<AVAssetTrack*>* tracks = asset != nil ? [asset tracksWithMediaType:AVMediaTypeAudio] : nil;
        AVAssetTrack* track = tracks.firstObject;
        if (track == nil) return juce::Result::fail(video.getFileName() + " has no sound.");
        NSError* error = nil;
        AVAssetReader* reader = [[AVAssetReader alloc] initWithAsset:asset error:&error];
        if (reader == nil) return juce::Result::fail("The Mac could not read the sound of " + video.getFileName() + ".");
        constexpr double rate = 48000.0;
        constexpr int channels = 2;
        NSDictionary* settings = @{
            AVFormatIDKey: @(kAudioFormatLinearPCM),
            AVSampleRateKey: @(rate),
            AVNumberOfChannelsKey: @(channels),
            AVLinearPCMBitDepthKey: @32,
            AVLinearPCMIsFloatKey: @YES,
            AVLinearPCMIsNonInterleaved: @NO,
            AVLinearPCMIsBigEndianKey: @NO,
        };
        AVAssetReaderTrackOutput* output = nil;
        @try
        {
            output = [[AVAssetReaderTrackOutput alloc] initWithTrack:track outputSettings:settings];
        }
        @catch (NSException*)
        {
            output = nil;
        }
        if (output == nil || ![reader canAddOutput:output])
            return juce::Result::fail("The Mac cannot convert the sound of " + video.getFileName() + ".");
        [reader addOutput:output];
        if (![reader startReading]) return juce::Result::fail("The Mac could not read the sound of " + video.getFileName() + ".");

        SongDecoder::FloatWavWriter writer;
        if (const auto opened = writer.open(wav, rate, channels); opened.failed()) return opened;
        std::vector<float> samples;
        for (;;)
        {
            CMSampleBufferRef sample = [output copyNextSampleBuffer];
            if (sample == nullptr) break;
            CMBlockBufferRef data = CMSampleBufferGetDataBuffer(sample);
            const size_t bytes = data != nullptr ? CMBlockBufferGetDataLength(data) : 0;
            bool ok = true;
            if (bytes > 0)
            {
                samples.resize(bytes / sizeof(float));
                ok = CMBlockBufferCopyDataBytes(data, 0, samples.size() * sizeof(float), samples.data()) == kCMBlockBufferNoErr
                  && writer.write(samples.data(), (int)(samples.size() / channels));
            }
            CFRelease(sample);
            if (!ok)
            {
                [reader cancelReading];
                writer.close();
                wav.deleteFile();
                return juce::Result::fail("The sound of " + video.getFileName() + " could not be written.");
            }
        }
        const bool finished = reader.status == AVAssetReaderStatusCompleted;
        writer.close();
        if (!finished || writer.getFramesWritten() == 0)
        {
            wav.deleteFile();
            return juce::Result::fail("The Mac could not read the sound of " + video.getFileName() + ".");
        }
        return juce::Result::ok();
    }
}
}
