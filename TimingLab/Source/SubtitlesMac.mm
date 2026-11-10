// Automatic subtitles on the Mac: the system's speech recogniser (the Speech
// framework), on the computer only. A request that could not be recognised
// on the device is refused rather than sent to Apple's servers: a project's
// sound never leaves the computer.

#include "Subtitles.h"

#if JUCE_MAC

#import <Foundation/Foundation.h>
#import <Speech/Speech.h>
#include <atomic>

namespace Subtitles
{
namespace
{
juce::String text(NSString* string) { return string != nil ? juce::String::fromUTF8(string.UTF8String) : juce::String(); }

NSLocale* localeFor(const juce::String& language)
{
    if (language.isEmpty()) return [NSLocale currentLocale];
    return [NSLocale localeWithLocaleIdentifier:[NSString stringWithUTF8String:language.replaceCharacter('-', '_').toRawUTF8()]];
}

// The user's answer to "may this app use speech recognition" (asked by the
// system the first time; waits for the answer).
SFSpeechRecognizerAuthorizationStatus authorisation(const std::function<bool()>& keepGoing)
{
    auto status = [SFSpeechRecognizer authorizationStatus];
    if (status != SFSpeechRecognizerAuthorizationStatusNotDetermined) return status;
    auto answered = std::make_shared<std::atomic<bool>>(false);
    auto answer = std::make_shared<std::atomic<int>>((int)status);
    [SFSpeechRecognizer requestAuthorization:^(SFSpeechRecognizerAuthorizationStatus given)
    {
        answer->store((int)given);
        answered->store(true);
    }];
    for (int waited = 0; !answered->load() && waited < 3000 && (!keepGoing || keepGoing()); ++waited) juce::Thread::sleep(100);
    return answered->load() ? (SFSpeechRecognizerAuthorizationStatus)answer->load() : SFSpeechRecognizerAuthorizationStatusNotDetermined;
}
}

bool available(juce::String& why)
{
    @autoreleasepool
    {
        // (The system stops an app that asks without saying why in its Info.plist.)
        if ([[NSBundle mainBundle] objectForInfoDictionaryKey:@"NSSpeechRecognitionUsageDescription"] == nil)
        {
            why = "This build of the app cannot ask to use speech recognition.";
            return false;
        }
        const auto status = [SFSpeechRecognizer authorizationStatus];
        if (status == SFSpeechRecognizerAuthorizationStatusDenied || status == SFSpeechRecognizerAuthorizationStatusRestricted)
        {
            why = "Speech recognition is turned off for this app. Turn it on in System Settings > Privacy & Security > Speech Recognition.";
            return false;
        }
        return true;
    }
}

juce::StringArray languages()
{
    @autoreleasepool
    {
        juce::StringArray found;
        for (NSLocale* locale in [SFSpeechRecognizer supportedLocales])
        {
            SFSpeechRecognizer* recogniser = [[SFSpeechRecognizer alloc] initWithLocale:locale];
            if (recogniser != nil && recogniser.supportsOnDeviceRecognition) found.add(text(locale.localeIdentifier).replaceCharacter('_', '-'));
        }
        found.sort(true);
        return found;
    }
}

Result transcribe(const juce::File& audio, const Options& options, const std::function<bool()>& keepGoing)
{
    @autoreleasepool
    {
        Result result;
        if (!available(result.error)) return result;
        if (!audio.existsAsFile())
        {
            result.error = "The sound to listen to is not there.";
            return result;
        }
        const auto status = authorisation(keepGoing);
        if (status != SFSpeechRecognizerAuthorizationStatusAuthorized)
        {
            result.error = status == SFSpeechRecognizerAuthorizationStatusNotDetermined
                ? "Speech recognition was not allowed in time. Answer the system's question, then try again."
                : "Speech recognition is turned off for this app. Turn it on in System Settings > Privacy & Security > Speech Recognition.";
            return result;
        }
        SFSpeechRecognizer* recogniser = [[SFSpeechRecognizer alloc] initWithLocale:localeFor(options.language)];
        if (recogniser == nil || !recogniser.available)
        {
            result.error = "The Mac has no speech recogniser for that language" + (options.language.isNotEmpty() ? " (" + options.language + ")." : juce::String("."));
            return result;
        }
        if (!recogniser.supportsOnDeviceRecognition)
        {
            result.error = "The Mac cannot recognise that language on this computer (it would send the sound to Apple, which this app does not do). "
                           "Add the language in System Settings > Keyboard > Dictation, or choose another.";
            return result;
        }
        SFSpeechURLRecognitionRequest* request =
            [[SFSpeechURLRecognitionRequest alloc] initWithURL:[NSURL fileURLWithPath:[NSString stringWithUTF8String:audio.getFullPathName().toRawUTF8()]]];
        request.requiresOnDeviceRecognition = YES;
        request.shouldReportPartialResults = NO;
        request.taskHint = SFSpeechRecognitionTaskHintDictation;
        if (@available(macOS 13.0, *)) request.addsPunctuation = YES;

        auto done = std::make_shared<std::atomic<bool>>(false);
        auto words = std::make_shared<std::vector<Word>>();
        auto failure = std::make_shared<juce::String>();
        SFSpeechRecognitionTask* task = [recogniser recognitionTaskWithRequest:request
                                                                 resultHandler:^(SFSpeechRecognitionResult* heard, NSError* error)
        {
            if (done->load()) return;
            if (heard != nil && heard.isFinal)
            {
                // (A long file comes as several final results, each with its own words.)
                for (SFTranscriptionSegment* segment in heard.bestTranscription.segments)
                {
                    Word word;
                    word.text = text(segment.substring);
                    word.start = segment.timestamp;
                    word.end = segment.timestamp + segment.duration;
                    words->push_back(word);
                }
            }
            if (error != nil)
            {
                // "No speech detected" at the end of a sound with words is the end, not a failure.
                if (words->empty()) *failure = text(error.localizedDescription);
                done->store(true);
            }
        }];
        // The task ends itself (its state says so); a long sound gives several results on the way.
        while (!done->load())
        {
            if (keepGoing && !keepGoing())
            {
                [task cancel];
                done->store(true);
                result.error = "Stopped.";
                return result;
            }
            if (task.state == SFSpeechRecognitionTaskStateCompleted || task.state == SFSpeechRecognitionTaskStateCanceling)
            {
                juce::Thread::sleep(200); // (Its last result is on its way.)
                break;
            }
            juce::Thread::sleep(100);
        }
        done->store(true);
        result.words = *words;
        std::stable_sort(result.words.begin(), result.words.end(), [](const Word& a, const Word& b) { return a.start < b.start; });
        if (result.words.empty())
            result.error = failure->isNotEmpty() ? "No words were heard (" + *failure + ")." : juce::String("No words were heard.");
        return result;
    }
}
}

#endif
