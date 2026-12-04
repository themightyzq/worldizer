/**
    ProcessorAudioTest -- the real WorldizerAudioProcessor, driven like a host drives it.

      1. Host bypass keeps the delay (audit M18, HOUSE.md "Bypass"). Worldizer gives the host a
         bypass parameter (getBypassParameter), so JUCE's AU and VST3 wrappers run processBlock
         with that parameter on instead of processBlockBypassed. With bypass on, an impulse fed
         in must come out at exactly the delay the plugin reports (getLatencySamples), at full
         level, with nothing anywhere else. Checked at 44.1, 48 and 96 kHz and at block sizes
         64, 97 (not a power of two), 512 and 1024, for every supported layout. The measured
         delay is printed: it is the number the README's Known limitations quotes.
      2. Bus layouts (audit N7): mono in / mono out, mono in / stereo out and stereo in / stereo
         out are accepted; stereo in / mono out is refused. Each accepted layout, un-bypassed,
         turns a noise burst into finite, audible output on every output channel.
      4. A host block larger than it announced (prepare at 64, then 1024 at once) and an offline
         prepare must not crash and must give finite sound: the chain is fed in chunks no larger
         than the convolvers were prepared for (it used to crash in the offline warm-up).
      5. The delay is really kept: with the room convolver forced to a fixed delay
         (roomLatencyForTesting), the plugin reports it, and bypassed output lands exactly there.
         Worldizer's real delay is 0, so without this part test 1 could not fail.
      6. The output does not depend on the host's block size (WZ-31): offline, pink noise
         rendered through the default room at blocks 333 and 97 matches the 64-sample render to
         below -80 dB, at 44.1 and 96 kHz.
      3. Level readings (audit N5) and the activity flag (zqsfx_ui resting displays): a block at
         0.5 peak reads back as 0.5 on the input meter, the reading resets once read, the output
         meter sees the worldized click once the room's delay has passed, and a loud block counts
         as activity while a silent one does not.
    Room changes are waited out with isRenderIdle(), never isRendering(): the trace flag rises
    only when the render thread picks the job up, so a wait on it could end before the render
    began and the room then landed mid-test (WZ-33, about 1 run in 40 before the fix).
      7. A fresh insert is silent with no input (WZ-32): real time, every layout, 2 s of
         silence in, nothing out. Worldizer adds no sound of its own.
      8. A session saved with the removed parameters (0.0.11) still opens (WZ-32): Mix
         restores, it stays silent with no input, and saving it again drops the removed
         parameters while keeping every current one (with Mix still at 37 %).

    No editor is opened, so no window server is needed. Returns 0 on pass / nonzero on fail.
*/
#include <JuceHeader.h>
#include <cmath>
#include <iostream>
#include "../Source/Plugin/PluginProcessor.h"

namespace
{
int failures = 0;

void check (bool condition, const juce::String& what)
{
    std::cout << (condition ? "  PASS: " : "  FAIL: ") << what << std::endl;
    if (! condition)
        ++failures;
}

struct Layout
{
    const char* name;
    juce::AudioChannelSet in, out;
};

const Layout kLayouts[] = {
    { "mono -> mono",     juce::AudioChannelSet::mono(),   juce::AudioChannelSet::mono() },
    { "mono -> stereo",   juce::AudioChannelSet::mono(),   juce::AudioChannelSet::stereo() },
    { "stereo -> stereo", juce::AudioChannelSet::stereo(), juce::AudioChannelSet::stereo() },
};

bool applyLayout (WorldizerAudioProcessor& p, const Layout& l)
{
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add (l.in);
    layout.outputBuses.add (l.out);
    return p.setBusesLayout (layout);
}

void setParam (WorldizerAudioProcessor& p, const char* id, float realValue)
{
    auto* param = p.apvts.getParameter (id);
    param->setValueNotifyingHost (param->convertTo0to1 (realValue));
}

/** Runs `totalSamples` through the processor in host-sized blocks; `fill` writes the input
    for each block (absolute sample index), `onOut` reads the output. */
/** Waits until every requested room render or IR load has reached the engine (20 s cap). */
void waitForRenders (WorldizerAudioProcessor& p)
{
    for (int waited = 0; ! p.isRenderIdle() && waited < 20000; waited += 10)
        juce::Thread::sleep (10);
}

template <typename Fill, typename OnOut>
void run (WorldizerAudioProcessor& p, int blockSize, int totalSamples, Fill fill, OnOut onOut)
{
    const int numCh = juce::jmax (p.getTotalNumInputChannels(), p.getTotalNumOutputChannels());
    juce::AudioBuffer<float> buffer (numCh, blockSize);
    juce::MidiBuffer midi;
    for (int start = 0; start < totalSamples; start += blockSize)
    {
        const int n = juce::jmin (blockSize, totalSamples - start);
        juce::AudioBuffer<float> block (buffer.getArrayOfWritePointers(), numCh, n);
        block.clear();
        for (int ch = 0; ch < p.getTotalNumInputChannels(); ++ch)
            for (int i = 0; i < n; ++i)
                block.setSample (ch, i, fill (start + i));
        p.processBlock (block, midi);
        onOut (block, start);
    }
}
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;

    // Never read the user's real preset folder (a user preset named like the default room
    // would change the sound under test).
    const auto tempRoot = juce::File::createTempFile ("worldizer-audio-test");
    tempRoot.createDirectory();
    Worldizer::PresetManager::setUserPresetsFolderForTesting (tempRoot.getChildFile ("Presets"));

    // ---- 2 (layout acceptance first: the other parts depend on it) ----
    std::cout << "\n[2] Bus layouts" << std::endl;
    {
        WorldizerAudioProcessor p;
        for (const auto& l : kLayouts)
            check (applyLayout (p, l), juce::String ("accepts ") + l.name);
        check (! applyLayout (p, { "stereo -> mono", juce::AudioChannelSet::stereo(), juce::AudioChannelSet::mono() }),
               "refuses stereo -> mono");
    }

    const double rates[] = { 44100.0, 48000.0, 96000.0 };
    const int blocks[]   = { 64, 97, 512, 1024 };

    for (const auto& l : kLayouts)
    {
        WorldizerAudioProcessor p;
        p.setNonRealtime (true); // IR loads land directly, as in an offline bounce
        if (! applyLayout (p, l))
        {
            check (false, juce::String ("layout ") + l.name + " could be set");
            continue;
        }

        // ---- 1. Host bypass keeps the delay ----
        std::cout << "\n[1] Bypass keeps the delay, " << l.name << std::endl;
        setParam (p, "bypass", 1.0f);
        bool allAligned = true;
        juce::String worst;
        for (double sr : rates)
            for (int bs : blocks)
            {
                p.releaseResources();
                p.prepareToPlay (sr, bs);
                const int latency = p.getLatencySamples();
                const int impulseAt = 1000;
                const int total = impulseAt + latency + 4 * bs + 256;
                bool aligned = true;
                double peakElsewhere = 0.0;
                run (p, bs, total,
                     [=] (int i) { return i == impulseAt ? 1.0f : 0.0f; },
                     [&] (const juce::AudioBuffer<float>& out, int start)
                     {
                         for (int ch = 0; ch < out.getNumChannels(); ++ch)
                             for (int i = 0; i < out.getNumSamples(); ++i)
                             {
                                 const float v = out.getSample (ch, i);
                                 if (start + i == impulseAt + latency)
                                     aligned = aligned && std::abs (v - 1.0f) < 1.0e-6f;
                                 else
                                     peakElsewhere = juce::jmax (peakElsewhere, (double) std::abs (v));
                             }
                     });
                if (! aligned || peakElsewhere > 1.0e-6)
                {
                    allAligned = false;
                    worst = juce::String (sr) + " Hz / " + juce::String (bs) + ": impulse "
                          + (aligned ? "at the reported delay" : "NOT at the reported delay")
                          + ", " + juce::String (peakElsewhere, 6) + " elsewhere";
                }
                if (bs == 512)
                    std::cout << "    reported delay at " << sr << " Hz: " << latency << " samples" << std::endl;
            }
        check (allAligned, juce::String ("bypassed output is the input, delayed by exactly the reported delay")
                               + (worst.isNotEmpty() ? " (" + worst + ")" : juce::String()));

        // ---- 2. Each layout makes audible, finite sound un-bypassed ----
        std::cout << "\n[2] Un-bypassed output, " << l.name << std::endl;
        setParam (p, "bypass", 0.0f);
        p.releaseResources();
        p.prepareToPlay (48000.0, 512);
        juce::Random rng (7);
        std::vector<double> chanPeak ((size_t) p.getTotalNumOutputChannels(), 0.0);
        bool finite = true;
        run (p, 512, 48000,
             [&] (int i) { return i < 4800 ? rng.nextFloat() * 0.5f - 0.25f : 0.0f; },
             [&] (const juce::AudioBuffer<float>& out, int)
             {
                 for (int ch = 0; ch < out.getNumChannels(); ++ch)
                     for (int i = 0; i < out.getNumSamples(); ++i)
                     {
                         const float v = out.getSample (ch, i);
                         finite = finite && std::isfinite (v);
                         chanPeak[(size_t) ch] = juce::jmax (chanPeak[(size_t) ch], (double) std::abs (v));
                     }
             });
        check (finite, "output is finite");
        for (size_t ch = 0; ch < chanPeak.size(); ++ch)
            check (chanPeak[ch] > 1.0e-3, "output channel " + juce::String ((int) ch + 1) + " is audible (peak "
                                              + juce::String (chanPeak[ch], 4) + ")");

        // A stereo mic array makes a two-channel room response; on a mono track it must still
        // play (left capsule) and never touch memory it does not own.
        p.setMicConfiguration (Worldizer::MicArray::Configuration::StereoXY);
        // A requested render counts as work at once (WZ-33: isRendering() only rises
        // when the render thread picks the job up, so a wait on it could end before
        // the render began and the room landed mid-run).
        check (! p.isRenderIdle(), "a requested room render counts as pending at once");
        waitForRenders (p);
        check (p.isRenderIdle(), "the Stereo XY room finished rendering");
        double xyPeak = 0.0;
        bool xyFinite = true;
        run (p, 512, 48000,
             [&] (int i) { return i < 4800 ? rng.nextFloat() * 0.5f - 0.25f : 0.0f; },
             [&] (const juce::AudioBuffer<float>& out, int)
             {
                 for (int ch = 0; ch < out.getNumChannels(); ++ch)
                     for (int i = 0; i < out.getNumSamples(); ++i)
                     {
                         xyFinite = xyFinite && std::isfinite (out.getSample (ch, i));
                         xyPeak = juce::jmax (xyPeak, (double) std::abs (out.getSample (ch, i)));
                     }
             });
        check (xyFinite && xyPeak > 1.0e-3, "with a Stereo XY mic pair the output is finite and audible (peak "
                                               + juce::String (xyPeak, 4) + ")");
        p.setMicConfiguration (Worldizer::MicArray::Configuration::Single);
        waitForRenders (p);

        // ---- 3. Level readings + activity ----
        std::cout << "\n[3] Level readings and activity, " << l.name << std::endl;
        p.getAndResetInputPeak();
        p.getAndResetOutputPeak();
        const auto before = p.activity.loudBlockCount();
        run (p, 512, 512, [] (int i) { return i == 100 ? 0.5f : 0.0f; }, [] (auto&, int) {});
        check (std::abs (p.getAndResetInputPeak() - 0.5f) < 1.0e-6f, "a 0.5 peak reads 0.5 on the input meter");
        check (p.getAndResetInputPeak() == 0.0f, "the reading resets once it is read");
        check (p.activity.loudBlockCount() == before + 1, "a loud block counts as activity");
        // The worldized click reaches the output only after the source-to-mic delay (about
        // 27 ms in the default room, more than one 512-sample block), so read the output
        // meter after a quarter second. Reading it after the first block alone measured
        // whatever room tail an earlier part left ringing (WZ-33).
        run (p, 512, 12000, [] (int) { return 0.0f; }, [] (auto&, int) {});
        check (p.getAndResetOutputPeak() > 0.0f, "the output meter sees the processed sound");

        // Let the room tail die away completely, then a silent block must not count.
        run (p, 512, 48000 * 12, [] (int) { return 0.0f; }, [] (auto&, int) {});
        const auto quiet = p.activity.loudBlockCount();
        run (p, 512, 512, [] (int) { return 0.0f; }, [] (auto&, int) {});
        check (p.activity.loudBlockCount() == quiet, "a silent block (bed off, tail gone) is not activity");
    }

 // ---- 4. Oversized host blocks ----
    std::cout << "\n[4] A block larger than announced" << std::endl;
    {
        WorldizerAudioProcessor p;
        applyLayout (p, kLayouts[2]);
        p.prepareToPlay (48000.0, 64);
        // Change the room so the convolvers crossfade to a new response while the oversized
        // blocks arrive: the overrun only happened during a crossfade.
        p.setMicConfiguration (Worldizer::MicArray::Configuration::StereoXY);
        waitForRenders (p);
        p.setMicPattern (Worldizer::MicPattern::Shotgun); // a second swap, landing mid-run
        juce::Random rng (3);
        bool finite = true;
        double peak = 0.0;
        run (p, 1024, 48000 * 3,
             [&] (int i) { return rng.nextFloat() * 0.5f - 0.25f; },
             [&] (const juce::AudioBuffer<float>& out, int)
             {
                 for (int ch = 0; ch < out.getNumChannels(); ++ch)
                     for (int i = 0; i < out.getNumSamples(); ++i)
                     {
                         finite = finite && std::isfinite (out.getSample (ch, i));
                         peak = juce::jmax (peak, (double) std::abs (out.getSample (ch, i)));
                     }
                 juce::Thread::sleep (1); // let the render thread's swap land between blocks
             });
        check (finite && peak > 1.0e-3, "prepared for 64, sent 1024 at a time: no crash, finite and audible (peak "
                                           + juce::String (peak, 4) + ")");
    }

    // ---- 5. A forced delay is reported and kept by bypass ----
    std::cout << "\n[5] Bypass keeps a non-zero delay" << std::endl;
    WorldizerAudioProcessor::roomLatencyForTesting() = 256;
    {
        WorldizerAudioProcessor p;
        applyLayout (p, kLayouts[2]);
        p.setNonRealtime (true);
        setParam (p, "bypass", 1.0f);
        for (int bs : { 64, 97, 512 })
        {
            p.releaseResources();
            p.prepareToPlay (48000.0, bs);
            const int latency = p.getLatencySamples();
            check (latency > 0, "block " + juce::String (bs) + ": the plugin reports the forced delay ("
                                    + juce::String (latency) + " samples)");
            const int impulseAt = 700;
            bool aligned = false;
            double elsewhere = 0.0;
            run (p, bs, impulseAt + latency + 4 * bs + 256,
                 [=] (int i) { return i == impulseAt ? 1.0f : 0.0f; },
                 [&] (const juce::AudioBuffer<float>& out, int start)
                 {
                     for (int ch = 0; ch < out.getNumChannels(); ++ch)
                         for (int i = 0; i < out.getNumSamples(); ++i)
                         {
                             const float v = out.getSample (ch, i);
                             if (start + i == impulseAt + latency)
                                 aligned = std::abs (v - 1.0f) < 1.0e-6f;
                             else
                                 elsewhere = juce::jmax (elsewhere, (double) std::abs (v));
                         }
                 });
            check (aligned && elsewhere < 1.0e-6, "block " + juce::String (bs)
                                                      + ": bypassed impulse lands exactly at the reported delay");
        }
    }
    WorldizerAudioProcessor::roomLatencyForTesting() = 0;

    // ---- 6. The sound does not depend on the host's block size (WZ-31) ----
    // A fresh processor per render, prepared the same way (offline, stereo), fed the same pink
    // noise. Each render must match the 64-sample one to below -80 dB (difference energy / signal
    // energy). (Until 0.0.13 the looped room-tone bed and mic self-noise were the cause; they are
    // gone, WZ-32, and the room alone must stay block-size invariant.)
    std::cout << "\n[6] Output is the same at every block size" << std::endl;
    {
        struct Case { const char* name; double sr; };
        const Case cases[] = {
            { "the room, 44.1 kHz", 44100.0 },
            { "the room, 96 kHz",   96000.0 },
        };

        for (const auto& c : cases)
        {
            const int total = (int) c.sr; // 1 s: QA saw the worst of it in the first 0.1 s
            std::vector<float> pink ((size_t) total);
            {
                juce::Random rng (2026);
                float b0 = 0, b1 = 0, b2 = 0; // Paul Kellet's economy pink filter
                for (auto& v : pink)
                {
                    const float w = rng.nextFloat() * 2.0f - 1.0f;
                    b0 = 0.99765f * b0 + w * 0.0990460f;
                    b1 = 0.96300f * b1 + w * 0.2965164f;
                    b2 = 0.57000f * b2 + w * 1.0526913f;
                    v = 0.1f * (b0 + b1 + b2 + w * 0.1848f);
                }
            }

            bool layoutOk = true;
            auto render = [&] (int bs)
            {
                WorldizerAudioProcessor p;
                layoutOk = applyLayout (p, kLayouts[2]) && layoutOk;
                p.setNonRealtime (true);
                p.prepareToPlay (c.sr, bs);
                juce::AudioBuffer<float> out (p.getTotalNumOutputChannels(), total);
                run (p, bs, total, [&] (int i) { return pink[(size_t) i]; },
                     [&] (const juce::AudioBuffer<float>& b, int start)
                     {
                         for (int ch = 0; ch < out.getNumChannels(); ++ch)
                             out.copyFrom (ch, start, b, ch, 0, b.getNumSamples());
                     });
                return out;
            };

            const auto ref = render (64);
            for (int bs : { 333, 97 })
            {
                const auto got = render (bs);
                double sig = 0.0, diff = 0.0;
                for (int ch = 0; ch < ref.getNumChannels(); ++ch)
                    for (int i = 0; i < total; ++i)
                    {
                        const double a = ref.getSample (ch, i), d = got.getSample (ch, i) - a;
                        sig += a * a;
                        diff += d * d;
                    }
                const double db = 10.0 * std::log10 ((diff + 1.0e-30) / (sig + 1.0e-30));
                check (sig > 0.0 && db < -80.0,
                       juce::String (c.name) + ": block " + juce::String (bs) + " matches block 64 (difference "
                           + juce::String (db, 1) + " dB, limit -80 dB)");
            }
            check (layoutOk, juce::String (c.name) + ": the stereo layout could be set");
        }
    }

    // ---- 7. A fresh insert is silent until sound goes in (WZ-32) ----
    // ZQ, 2026-11-23: a new Worldizer on an empty REAPER track, transport stopped, hummed (the
    // default room's room-tone bed played with no input). Driven like that host: real time, a
    // fresh processor at its defaults, every layout, 2 s of silence in 512-sample blocks. Nothing
    // may come out: Worldizer adds no sound of its own.
    std::cout << "\n[7] A fresh insert is silent with no input" << std::endl;
    for (const auto& l : kLayouts)
    {
        WorldizerAudioProcessor p;
        if (! applyLayout (p, l))
        {
            check (false, juce::String ("layout ") + l.name + " could be set");
            continue;
        }
        p.prepareToPlay (48000.0, 512);
        double peak = 0.0;
        run (p, 512, 2 * 48000, [] (int) { return 0.0f; },
             [&] (const juce::AudioBuffer<float>& b, int)
             {
                 for (int ch = 0; ch < b.getNumChannels(); ++ch)
                     peak = juce::jmax (peak, (double) b.getMagnitude (ch, 0, b.getNumSamples()));
             });
        check (peak < 1.0e-6, juce::String (l.name) + ": silent in, silent out (peak "
                                  + juce::String (juce::Decibels::gainToDecibels (peak, -200.0), 1) + " dBFS)");
    }

    // ---- 8. A session saved before the layers were removed still opens (WZ-32) ----
    // 0.0.11 sessions also store the Speaker, Drive, Microphone, Self-Noise and Ambient
    // parameters. Such a session must restore the parameters that remain (Mix here), stay
    // silent with no input, and stop carrying the removed ones when it is saved again.
    std::cout << "\n[8] An old session with the removed parameters still opens" << std::endl;
    {
        const char* removed[] = { "sourceCharacter", "sourceDrive", "micCharacter", "micNoise", "ambientLevel" };
        juce::MemoryBlock oldSession;
        {
            WorldizerAudioProcessor writer;
            writer.getStateInformation (oldSession);
            auto xml = juce::AudioProcessor::getXmlFromBinary (oldSession.getData(), (int) oldSession.getSize());
            check (xml != nullptr, "a saved session reads back as XML");
            if (xml != nullptr)
            {
                for (auto* e : xml->getChildWithTagNameIterator ("PARAM"))
                    if (e->getStringAttribute ("id") == "mix")
                        e->setAttribute ("value", 37.0);
                for (const char* id : removed)
                {
                    auto* e = xml->createNewChildElement ("PARAM");
                    e->setAttribute ("id", id);
                    e->setAttribute ("value", 3.0);
                }
                oldSession.reset();
                juce::AudioProcessor::copyXmlToBinary (*xml, oldSession);
            }
        }

        WorldizerAudioProcessor p;
        applyLayout (p, kLayouts[2]);
        p.setStateInformation (oldSession.getData(), (int) oldSession.getSize());
        check (std::abs (p.apvts.getRawParameterValue ("mix")->load() - 37.0f) < 0.01f,
               "Mix restores from the old session (37 %)");

        p.prepareToPlay (48000.0, 512);
        double peak = 0.0;
        run (p, 512, 48000, [] (int) { return 0.0f; },
             [&] (const juce::AudioBuffer<float>& b, int)
             {
                 for (int ch = 0; ch < b.getNumChannels(); ++ch)
                     peak = juce::jmax (peak, (double) b.getMagnitude (ch, 0, b.getNumSamples()));
             });
        check (peak < 1.0e-6, "the old session is silent with no input (peak "
                                  + juce::String (juce::Decibels::gainToDecibels (peak, -200.0), 1) + " dBFS)");

        juce::MemoryBlock resaved;
        p.getStateInformation (resaved);
        int stale = 0;
        juce::StringArray kept;
        double resavedMix = -1.0;
        if (auto xml = juce::AudioProcessor::getXmlFromBinary (resaved.getData(), (int) resaved.getSize()))
            for (auto* e : xml->getChildWithTagNameIterator ("PARAM"))
            {
                const auto id = e->getStringAttribute ("id");
                kept.add (id);
                if (id == "mix")
                    resavedMix = e->getDoubleAttribute ("value");
                for (const char* r : removed)
                    if (id == r)
                        ++stale;
            }
        check (stale == 0, "saving it again drops the removed parameters (" + juce::String (stale) + " left)");
        bool allKept = true;
        for (auto* param : p.getParameters())
            if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (param))
                allKept = kept.contains (withId->paramID) && allKept;
        check (allKept, "saving it again keeps every current parameter (" + kept.joinIntoString (", ") + ")");
        check (std::abs (resavedMix - 37.0) < 0.01, "and Mix is still 37 % after the re-save");
    }

    Worldizer::PresetManager::setUserPresetsFolderForTesting ({});
    tempRoot.deleteRecursively();

    std::cout << (failures == 0 ? "\nProcessorAudioTest: PASS\n" : "\nProcessorAudioTest: FAIL\n");
    return failures == 0 ? 0 : 1;
}
