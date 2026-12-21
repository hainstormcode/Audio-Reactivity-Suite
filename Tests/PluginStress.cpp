// A small host that loads a built plug-in from its file, as a DAW does (its own
// copy of JUCE, the plug-in's real VST3 interface), and works it hard:
//   LyricVSTPluginStress <plugin.vst3> [rounds] [seed]
// Each round: a new instance (sometimes two or three at once), a random sample
// rate and block size, blocks of every size up to it (and empty ones), audio
// that is music, silence, full scale, denormal or not a number, random
// automation from the audio thread, state saved and restored while audio
// runs, the editor opened, resized and closed while audio runs, offline
// passes with a moving transport, prepare and release cycles. It checks that
// the audio passes through untouched (the plug-ins are visual: they never
// change the sound), that nothing is NaN that was not, that state restores to
// the same state, and how long blocks take. Not a test (it needs a built
// plug-in): see HANDOFF.md.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <atomic>
#include <cmath>
#if JUCE_MAC
 #include <mach/mach.h>
 #include <mach/thread_policy.h>
 #include <mach/mach_time.h>
#endif
#include <iostream>
#include <thread>

namespace
{
// The audio threads run as Core Audio's do (real-time, time-constrained to
// the block's length), so a block's time is the plug-in's, not the time the
// thread waited while the editor's rendering had every core.
void makeRealTime(double blockSeconds)
{
   #if JUCE_MAC
    mach_timebase_info_data_t timebase;
    mach_timebase_info(&timebase);
    const double ticksPerSecond = 1.0e9 * (double)timebase.denom / (double)timebase.numer;
    thread_time_constraint_policy_data_t policy;
    policy.period = (uint32_t)(juce::jmax(0.0005, blockSeconds) * ticksPerSecond);
    policy.computation = (uint32_t)(juce::jmin(0.0005, blockSeconds * 0.5) * ticksPerSecond);
    policy.constraint = policy.period;
    policy.preemptible = 1;
    thread_policy_set(mach_thread_self(), THREAD_TIME_CONSTRAINT_POLICY, (thread_policy_t)&policy,
                      THREAD_TIME_CONSTRAINT_POLICY_COUNT);
   #else
    juce::ignoreUnused(blockSeconds);
   #endif
}

int failures = 0;
void check(bool ok, const juce::String& what)
{
    if (ok) return;
    ++failures;
    std::cerr << "FAIL: " << what << std::endl;
}

struct PlayHead final : juce::AudioPlayHead
{
    std::atomic<double> seconds { 0.0 }, bpm { 120.0 };
    std::atomic<bool> playing { true };
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setTimeInSeconds(seconds.load());
        info.setIsPlaying(playing.load());
        info.setBpm(bpm.load());
        info.setPpqPosition(seconds.load() * bpm.load() / 60.0);
        info.setTimeSignature(TimeSignature { 4, 4 });
        return info;
    }
};

// Fills the buffer with one kind of sound.
void fill(juce::AudioBuffer<float>& buffer, int kind, double& phase, double rate, juce::Random& random)
{
    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            float value = 0.0f;
            switch (kind)
            {
                case 0: value = (float)(0.3 * std::sin(phase + i * juce::MathConstants<double>::twoPi * 220.0 / rate)
                                      + 0.2 * (random.nextFloat() - 0.5f)); break;
                case 1: value = 0.0f; break;
                case 2: value = (i & 1) ? 1.0f : -1.0f; break;
                case 3: value = 1.0e-39f; break;                                   // Denormal.
                case 4: value = (i % 7 == 0) ? std::numeric_limits<float>::quiet_NaN() : 0.1f; break;
                case 5: value = (i % 11 == 0) ? std::numeric_limits<float>::infinity() : -0.2f; break;
                default: value = random.nextFloat() * 8.0f - 4.0f; break;         // Far over full scale.
            }
            buffer.setSample(channel, i, value);
        }
    phase += buffer.getNumSamples() * juce::MathConstants<double>::twoPi * 220.0 / rate;
}

bool sameSamples(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    for (int channel = 0; channel < juce::jmin(a.getNumChannels(), b.getNumChannels()); ++channel)
        for (int i = 0; i < juce::jmin(a.getNumSamples(), b.getNumSamples()); ++i)
        {
            const float x = a.getSample(channel, i), y = b.getSample(channel, i);
            if (std::isnan(x) && std::isnan(y)) continue;
            if (x != y) return false;
        }
    return true;
}

juce::MemoryBlock stateOf(juce::AudioPluginInstance& plugin)
{
    juce::MemoryBlock state;
    plugin.getStateInformation(state);
    return state;
}
}

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    if (argc < 2)
    {
        std::cerr << "LyricVSTPluginStress <plugin.vst3> [rounds] [seed]\n";
        return 1;
    }
    const juce::String path = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1])).getFullPathName();
    const int rounds = argc > 2 ? juce::String(argv[2]).getIntValue() : 12;
    juce::Random random(argc > 3 ? juce::String(argv[3]).getIntValue() : 1);
    // STRESS_NORMAL_PRIORITY=1: plain threads (the worst a host could do).
    const bool realTime = juce::SystemStats::getEnvironmentVariable("STRESS_NORMAL_PRIORITY", {}).isEmpty();

    juce::AudioPluginFormatManager formats;
    formats.addFormat(std::make_unique<juce::VST3PluginFormat>());
    juce::OwnedArray<juce::PluginDescription> found;
    formats.getFormat(0)->findAllTypesForFile(found, path);
    if (found.isEmpty())
    {
        std::cerr << "No plug-in in " << path << '\n';
        return 1;
    }
    const auto description = *found[0];
    std::cout << "Plug-in: " << description.name << " " << description.version << " by " << description.manufacturerName
              << " (" << description.numInputChannels << " in, " << description.numOutputChannels << " out)" << std::endl;

    const double rates[] { 22050.0, 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 };
    const int blocks[] { 1, 16, 64, 333, 512, 1024, 4096 };
    double slowestMs = 0.0, totalMs = 0.0;
    juce::int64 totalOver = 0;
    juce::int64 processed = 0;

    for (int round = 0; round < rounds; ++round)
    {
        const double rate = rates[random.nextInt((int)std::size(rates))];
        const int block = blocks[random.nextInt((int)std::size(blocks))];
        const int instances = 1 + (random.nextInt(4) == 0 ? random.nextInt(3) : 0);
        std::cout << "Round " << round << ": " << instances << " instance(s) at " << rate << " Hz, blocks up to " << block << std::endl;

        std::vector<std::unique_ptr<juce::AudioPluginInstance>> plugins;
        std::vector<std::unique_ptr<PlayHead>> playHeads;
        for (int i = 0; i < instances; ++i)
        {
            juce::String error;
            auto plugin = formats.createPluginInstance(description, rate, block, error);
            check(plugin != nullptr, "the plug-in instantiates: " + error);
            if (plugin == nullptr) continue;
            // The layouts a host asks for: stereo, then mono when the plug-in takes it.
            auto layout = plugin->getBusesLayout();
            if (random.nextInt(3) == 0)
            {
                juce::AudioProcessor::BusesLayout mono;
                mono.inputBuses.add(juce::AudioChannelSet::mono());
                mono.outputBuses.add(juce::AudioChannelSet::mono());
                if (plugin->checkBusesLayoutSupported(mono)) plugin->setBusesLayout(mono);
            }
            auto playHead = std::make_unique<PlayHead>();
            playHead->bpm = 60.0 + random.nextInt(140);
            plugin->setPlayHead(playHead.get());
            plugin->setRateAndBufferSizeDetails(rate, block);
            plugin->prepareToPlay(rate, block);
            check(plugin->getLatencySamples() == 0, "no latency");
            check(plugin->getTailLengthSeconds() == 0.0, "no tail");
            // Parameters: names, text for values, and back.
            for (auto* parameter : plugin->getParameters())
            {
                check(parameter->getName(64).isNotEmpty(), "every parameter has a name");
                for (const float v : { 0.0f, 0.37f, 1.0f })
                {
                    const auto text = parameter->getText(v, 64);
                    const float back = parameter->getValueForText(text);
                    check(std::isfinite(back) && back >= -0.0001f && back <= 1.0001f,
                          "parameter text converts back: " + parameter->getName(64) + " '" + text + "'");
                }
            }
            plugins.push_back(std::move(plugin));
            playHeads.push_back(std::move(playHead));
        }
        if (plugins.empty()) continue;

        // The audio thread: blocks of every size, automation, offline passes.
        std::atomic<bool> stop { false };
        std::atomic<int> nanIntroduced { 0 }, changed { 0 };
        std::atomic<double> slowest { 0.0 };
        // Blocks that took more than half of their own length in real time
        // (and over a millisecond): where a busy host would drop out.
        std::atomic<int> overBudget { 0 };
        std::vector<std::thread> audio;
        std::atomic<juce::int64> blocksDone { 0 };
        for (size_t p = 0; p < plugins.size(); ++p)
            audio.emplace_back([&, p, seed = random.nextInt()]
            {
                juce::Random r(seed);
                if (realTime) makeRealTime(block / rate);
                auto& plugin = *plugins[p];
                auto& playHead = *playHeads[p];
                const int channels = juce::jmax(plugin.getTotalNumInputChannels(), plugin.getTotalNumOutputChannels());
                juce::AudioBuffer<float> buffer(channels, block), original(channels, block);
                juce::MidiBuffer midi;
                double phase = 0.0;
                const auto parameters = plugin.getParameters();
                while (!stop.load())
                {
                    const int samples = r.nextInt(6) == 0 ? 0 : 1 + r.nextInt(block);
                    buffer.setSize(channels, samples, false, false, true);
                    original.setSize(channels, samples, false, false, true);
                    const int kind = r.nextInt(10) < 6 ? 0 : r.nextInt(7);
                    fill(buffer, kind, phase, rate, r);
                    original.makeCopyOf(buffer, true);
                    // Automation, as a host sends it during playback.
                    if (!parameters.isEmpty() && r.nextInt(3) == 0)
                        for (int k = 0; k < 1 + r.nextInt(4); ++k)
                        {
                            auto* parameter = parameters[r.nextInt(parameters.size())];
                            const int extreme = r.nextInt(5);
                            parameter->setValue(extreme == 0 ? 0.0f : extreme == 1 ? 1.0f : r.nextFloat());
                        }
                    if (r.nextInt(200) == 0)
                    {
                        // An offline bounce: non-realtime, the transport from the start.
                        plugin.setNonRealtime(!plugin.isNonRealtime());
                        playHead.seconds = 0.0;
                    }
                    playHead.playing = r.nextInt(50) != 0;
                    const auto started = juce::Time::getMillisecondCounterHiRes();
                    {
                        const juce::ScopedLock lock(plugin.getCallbackLock());
                        plugin.processBlock(buffer, midi);
                    }
                    const double ms = juce::Time::getMillisecondCounterHiRes() - started;
                    if (ms > slowest.load()) slowest = ms;
                    if (ms > 1.0 && ms > 500.0 * samples / rate) ++overBudget;
                    playHead.seconds = playHead.seconds.load() + samples / rate;
                    // Visual plug-ins: the sound passes through as it came.
                    if (!sameSamples(buffer, original)) ++changed;
                    for (int c = 0; c < buffer.getNumChannels(); ++c)
                        for (int i = 0; i < buffer.getNumSamples(); ++i)
                            if (std::isnan(buffer.getSample(c, i)) && !std::isnan(original.getSample(c, i))) ++nanIntroduced;
                    ++blocksDone;
                }
            });

        // The message thread meanwhile: state, editors, prepare cycles.
        const auto until = juce::Time::getMillisecondCounterHiRes() + 2500.0;
        int stateTrips = 0, editors = 0;
        while (juce::Time::getMillisecondCounterHiRes() < until)
        {
            auto& plugin = *plugins[(size_t)random.nextInt((int)plugins.size())];
            switch (random.nextInt(6))
            {
                case 0:
                case 1:
                {
                    // Saved and restored while audio runs, then saved again: the same.
                    const auto saved = stateOf(plugin);
                    check(saved.getSize() > 0, "the plug-in saves a state");
                    plugin.setStateInformation(saved.getData(), (int)saved.getSize());
                    ++stateTrips;
                    break;
                }
                case 2:
                {
                    // The editor, opened, resized and closed, with the message loop running.
                    std::unique_ptr<juce::AudioProcessorEditor> editor(plugin.createEditorIfNeeded());
                    check(editor != nullptr, "the plug-in has an editor");
                    if (editor != nullptr)
                    {
                        editor->setSize(760 + random.nextInt(1200), 620 + random.nextInt(800));
                        juce::MessageManager::getInstance()->runDispatchLoopUntil(80 + random.nextInt(250));
                        editor->setSize(780, 640);
                        juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
                        editor.reset();
                        ++editors;
                    }
                    break;
                }
                case 3:
                {
                    // Junk state from a damaged session must not take it down.
                    juce::MemoryBlock junk((size_t)random.nextInt(4096) + 1);
                    for (size_t i = 0; i < junk.getSize(); ++i) junk[i] = (char)random.nextInt(256);
                    if (random.nextBool()) { junk[0] = 'V'; junk[1] = 'C'; junk[2] = '2'; junk[3] = '!'; }
                    plugin.setStateInformation(junk.getData(), (int)junk.getSize());
                    break;
                }
                default:
                    juce::MessageManager::getInstance()->runDispatchLoopUntil(40);
                    break;
            }
        }
        stop = true;
        for (auto& thread : audio) thread.join();
        check(nanIntroduced.load() == 0, "the plug-in never makes a sample NaN (" + juce::String(nanIntroduced.load()) + ")");
        check(changed.load() == 0, "the sound passes through untouched (" + juce::String(changed.load()) + " blocks changed)");
        slowestMs = juce::jmax(slowestMs, slowest.load());
        processed += blocksDone.load();

        // Quiet: state round trip exact; release, prepare again at another rate.
        for (auto& plugin : plugins)
        {
            const auto first = stateOf(*plugin);
            plugin->setStateInformation(first.getData(), (int)first.getSize());
            const auto second = stateOf(*plugin);
            plugin->setStateInformation(second.getData(), (int)second.getSize());
            check(stateOf(*plugin) == second, "a restored state saves as the same state");
            plugin->releaseResources();
            const double next = rates[random.nextInt((int)std::size(rates))];
            plugin->setRateAndBufferSizeDetails(next, block);
            plugin->prepareToPlay(next, block);
            juce::AudioBuffer<float> buffer(juce::jmax(2, plugin->getTotalNumOutputChannels()), block);
            juce::MidiBuffer midi;
            buffer.clear();
            plugin->processBlock(buffer, midi);
            plugin->releaseResources();
        }
        std::cout << "  " << blocksDone.load() << " blocks, " << stateTrips << " state round trips, " << editors
                  << " editors; slowest block " << juce::String(slowest.load(), 2) << " ms; "
                  << overBudget.load() << " over half their real-time length" << std::endl;
        totalOver += overBudget.load();
        plugins.clear(); // Instances go, then the next round's come.
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    }
    std::cout << "Processed " << processed << " blocks; slowest " << juce::String(slowestMs, 2) << " ms; "
              << totalOver << " over half their real-time length. "
              << (failures == 0 ? "No failures." : juce::String(failures) + " failures.") << std::endl;
    juce::ignoreUnused(totalMs);
    return failures == 0 ? 0 : 1;
}
