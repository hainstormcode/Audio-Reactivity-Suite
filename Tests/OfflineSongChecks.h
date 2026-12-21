#pragma once

#include "AppProject.h"
#include "PluginProcessor.h"
#include "SongDecoder.h"
#include <stdexcept>

// Shared by both app editions and Timing Lab. A moved project's local
// candidate and the original absolute reference must both survive Save As.
inline void checkOfflineSong(const juce::File& scratch)
{
    const auto check = [](bool ok, const char* message)
    {
        if (!ok) throw std::runtime_error(message);
    };
    const auto moved = scratch.getChildFile("relocated");
    const auto recovery = scratch.getChildFile("recovery");
    check(moved.createDirectory().wasOk() && recovery.createDirectory().wasOk(), "set up offline folders");
    const auto original = scratch.getChildFile("original/song.wav");
    const auto candidate = moved.getChildFile("song.wav");
    const auto project = moved.getChildFile("edit" + AppProject::fileExtension());
    const auto copy = recovery.getChildFile(project.getFileName());
    auto state = AppEngine::makeSessionState(original, 120.0, 0.0, project);
    state.setProperty("audioRelative", "song.wav", nullptr);
    {
        auto processor = LyricVSTAudioProcessor::createForApp();
        AppEngine engine(*processor);
        auto blocked = state.createCopy();
        const juce::String remote = "//studio.invalid/music/song.wav";
        blocked.setProperty("audio", remote, nullptr);
        blocked.setProperty("audioRelative", remote, nullptr);
        check(engine.setSessionState(blocked, project).getFullPathName() == remote && engine.hasOfflineSong() && !engine.hasAudio(),
              "network song remains offline until selected");
        check(engine.getSessionState(copy)["audioRelative"].toString() == remote, "save offline network reference without rebasing");
        check(engine.setSessionState(state, project) == original && !engine.hasAudio() && engine.hasOfflineSong(), "report offline song");
        check(AppProject::save(project, *processor, engine).wasOk(), "save offline project");
        check(AppProject::save(copy, *processor, engine).wasOk(), "save offline recovery copy");
        for (const auto& file : { project, copy })
        {
            const auto xml = juce::XmlDocument::parse(file);
            const auto* saved = xml ? xml->getChildByName("Session") : nullptr;
            check(saved && saved->getStringAttribute("audio") == original.getFullPathName()
                      && file.getParentDirectory().getChildFile(saved->getStringAttribute("audioRelative")) == candidate,
                  "keep both paths and rebase relative location");
        }
        engine.removeAudio();
        const auto cleared = engine.getSessionState(project);
        check(!engine.hasOfflineSong() && !cleared.hasProperty("audio") && !cleared.hasProperty("audioRelative"), "explicit removal clears paths");
    }
    SongDecoder::FloatWavWriter writer;
    const float samples[512] {};
    check(writer.open(candidate, 48000.0, 2).wasOk() && writer.write(samples, 256), "return missing audio");
    writer.close();
    auto processor = LyricVSTAudioProcessor::createForApp();
    AppEngine engine(*processor);
    juce::File missing;
    check(AppProject::load(copy, *processor, engine, missing).wasOk() && missing == juce::File()
              && engine.hasAudio() && engine.getAudioFile() == candidate, "reconnect the relative song after recovery");
    check(original.getParentDirectory().createDirectory().wasOk() && candidate.copyFileTo(original), "restore original");
    engine.removeAudio();
    check(candidate.deleteFile(), "disconnect moved song");
    check(AppProject::load(project, *processor, engine, missing).wasOk() && missing == juce::File()
              && engine.getAudioFile() == original, "reconnect the absolute song");
}
