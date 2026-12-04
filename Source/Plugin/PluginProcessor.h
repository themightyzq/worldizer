#pragma once

#include <JuceHeader.h>
#include <array>
#include <optional>
#include <zqsfx_ui/zqsfx_ui.h> // ActivityFlag (resting displays)
#include "../DSP/ConvolutionEngine.h"
#include "../DSP/DistanceModel.h"
#include "RenderThread.h"
#include "PresetManager.h"
#include "../Shared/Constants.h"

/**
    Worldizer — main audio processor.

    Slice 2: a real-time convolution reverb. The input is convolved with the IR of
    the selected test scene (rendered on a background thread by the ray tracer and
    crossfaded in by the ConvolutionEngine), then blended with a latency-matched dry
    path and trimmed by input/output gain. A pre-baked default IR is embedded so the
    first audio is available immediately on cold start.
*/
class WorldizerAudioProcessor : public juce::AudioProcessor
{
public:
    WorldizerAudioProcessor();
    ~WorldizerAudioProcessor() override;

    //==============================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    //==============================================================================
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                        { return true; }

    //==============================================================================
    const juce::String getName() const override            { return JucePlugin_Name; }
    bool acceptsMidi() const override                      { return false; }
    bool producesMidi() const override                     { return false; }
    bool isMidiEffect() const override                     { return false; }
    // IR tail + the wet-path time-of-flight pre-delay (up to maxDelaySeconds),
    // so a tail-trimming host doesn't clip the tail at large source/mic distances.
    double getTailLengthSeconds() const override
    {
        return (double) Worldizer::kMaxIRLengthSeconds + (double) distanceModel.getSettings().maxDelaySeconds;
    }

    //==============================================================================
    int getNumPrograms() override                          { return 1; }
    int getCurrentProgram() override                       { return 0; }
    void setCurrentProgram (int) override                  {}
    const juce::String getProgramName (int) override       { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    //==============================================================================
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorParameter* getBypassParameter() const override { return bypassParam; }

    //==============================================================================
    // === Preset selection (presets are .wzpreset bundles loaded by PresetManager) ===
    juce::String getCurrentPresetId() const;
    /** Loads a preset (its room geometry, baked IR and default source/mic spacing). */
    void         setCurrentPresetId (const juce::String& presetId);
    juce::StringArray getAvailablePresetIds() const;
    juce::Array<Worldizer::WzPresetIO::Loaded> getAvailablePresetMetadata() const;
    Worldizer::PresetManager& getPresetManager() noexcept { return *presetManager; }
    std::optional<Worldizer::WzPresetIO::Loaded> getCurrentPresetMetadata() const;
    bool isRendering() const noexcept;
    /** True when no room render or IR load is queued or running (see RenderThread::isIdle).
        Wait on this, not on isRendering(), to know a requested room is in the engine. */
    bool isRenderIdle() const;

    // === Live scene editing (Slice 4 / 5) ===
    // All of these mutate the current (ephemeral) scene and re-render the IR
    // (preview quality during drag, full on release / for discrete changes). Edits
    // are NOT written back to the preset on disk.

    /** Copies an edited scene's source + mic array into the live scene and re-renders.
        Used by RoomView2D for spatial drags (position / rotation). */
    void applyEditedScene (const Worldizer::Scene& scene, bool fullQuality);

    /** Same scene copy + distance-model refresh but WITHOUT a render — used on
        state restore when the edited scene's IR was cached in the state blob
        (Soundminer: re-instantiation must not trigger re-rendering). */
    void applyEditedSceneNoRender (const Worldizer::Scene& scene);

    /** Reverts the source + mic array to the current preset's on-disk defaults
        (keeps any drawn sector geometry). Returns false if there's nothing to revert. Message thread. */
    bool resetPositionsToPresetDefault();

    /** Returns a copy of the live scene (source + mic array + geometry). */
    Worldizer::Scene getCurrentScene() const;

    /** Monotonic revision of the live scene — bumps on every scene mutation
        (edits, preset loads, state restore). Lets the editor detect out-of-band
        changes that keep the same preset id (e.g. a state restore with a
        different mic config) without diffing scene contents every tick. */
    int getSceneRevision() const noexcept { return sceneRevision.load(); }

    // --- Source ---
    void setSourcePosition (Worldizer::Vec3 pos, bool fullQuality);
    void setSourcePattern (Worldizer::SourcePattern pattern);
    Worldizer::SourcePattern getSourcePattern() const;
    void setSourceOrientation (Worldizer::Vec3 dir);
    Worldizer::Vec3 getSourceOrientation() const;

    // --- Mic array configuration / pattern ---
    void setMicConfiguration (Worldizer::MicArray::Configuration config);
    Worldizer::MicArray::Configuration getMicConfiguration() const;
    void setMicPattern (Worldizer::MicPattern pattern);
    Worldizer::MicPattern getMicPattern() const;
    void setXYAngleDegrees (float deg, bool fullQuality);
    float getXYAngleDegrees() const;

    // --- Per-mic position / orientation ---
    void setMicPositionImmediate (int micIndex, Worldizer::Vec3 pos, bool fullQuality);
    Worldizer::Vec3 getMicPosition (int micIndex) const;
    void setXYArrayPosition (Worldizer::Vec3 pos, bool fullQuality);
    void setMicOrientation (int micIndex, Worldizer::Vec3 dir, bool fullQuality);
    Worldizer::Vec3 getMicOrientation (int micIndex) const;
    void setXYOrientation (Worldizer::Vec3 dir, bool fullQuality);

    /** Deprecated Slice 4 single-mic helper — routes to source + primary mic. */
    [[deprecated ("Use setSourcePosition / setMicPositionImmediate / applyEditedScene")]]
    void setSourceAndMicPositions (Worldizer::Vec3 sourcePos, Worldizer::Vec3 micPos, bool fullQuality);

    // === Sidebar UI state (persisted in plugin state) ===
    bool getSidebarCollapsed() const noexcept { return sidebarCollapsed.load(); }
    void setSidebarCollapsed (bool shouldBeCollapsed) { sidebarCollapsed.store (shouldBeCollapsed); }

    // === Editor window size persistence (persisted in plugin state) ===
    // 0 means "never set — use the editor's own default size". Stored on the
    // processor (the editor is transient and can be destroyed/recreated by the
    // host) so a resized window survives close/reopen. Not preset data — window
    // size is session state, like sidebarCollapsed above.
    int  getEditorWidth() const noexcept  { return editorWidth.load(); }
    int  getEditorHeight() const noexcept { return editorHeight.load(); }
    void setEditorSize (int width, int height) noexcept
    {
        editorWidth.store (width);
        editorHeight.store (height);
    }

    /** Called by the editor when the PresetBrowser renames the CURRENTLY LOADED
        user preset. Updates the processor's bookkeeping id (and cached metadata
        name) in place — an identity update only, NOT a preset switch: it does
        not reload from disk, re-render, or touch the dirty/shell-converted
        flags, because the on-disk scene itself hasn't changed. No-op if
        `oldId` no longer matches the currently loaded preset (e.g. the user
        switched presets while the rename dialog was open). Message thread. */
    void notifyCurrentPresetRenamed (const juce::String& oldId, const juce::String& newId,
                                     const juce::String& newName);

    // === Room-shell conversion (make the preset's own walls editable) ===
    /** Converts the current preset's brush-built room shell into an editable
        sector (SectorGeometry::convertRoomShell). Called on entering edit mode.
        Deliberately does NOT re-render: the acoustics only change on the user's
        first actual edit. Returns false when the scene already has sectors or
        has no closed shell (open-air scenes). Message thread. */
    bool convertRoomShellForEditing();

    // === Edit-mode dirty flag (Slice 6a) ===
    // Set by the editor when the user mutates GEOMETRY (sectors / vertices / linedefs
    // / sector heights / materials). Drives the "uncommitted edits" prompt on preset
    // switch, and is cleared by Save-As. Source / mic drags do NOT touch it — those
    // remain ephemeral session state.
    bool hasUncommittedEdits() const noexcept { return dirtyFlag.load(); }
    void markDirty() noexcept                 { dirtyFlag.store (true); }
    void clearDirtyFlag() noexcept            { dirtyFlag.store (false); }

    // === Save As (Slice 6a) ===
    /** Renders the current live scene to a full-quality IR (synchronous — on the
        message thread; ~0.2 s typical) and writes a `.wzpreset` bundle into the user
        library folder. On success the new preset is rescanned, selected, and the
        dirty flag is cleared. Returns true on success; on failure fills errorOut. */
    bool saveCurrentSceneAsPreset (const juce::String& presetName,
                                   const juce::String& category,
                                   const juce::String& description,
                                   const juce::StringArray& tags,
                                   bool overwriteExisting,
                                   juce::String& errorOut);

    // === Deprecated Slice 2 scene API (mapped onto presets for compatibility) ===
    [[deprecated ("Use getCurrentPresetId")]] juce::String getCurrentSceneName() const;
    [[deprecated ("Use setCurrentPresetId")]] void setCurrentSceneName (const juce::String& sceneName);

    // === Built-in audition test signals ===
    /** Triggers a built-in dry test signal to play once through the worldizing
        chain (so a scene can be auditioned without host content). Index matches
        getTestSignalNames(). RT-safe to call from the message thread. */
    void triggerTestSignal (int index);
    static juce::StringArray getTestSignalNames();

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void renderCurrentScene (bool fullQuality, float crossfadeMs);
    void loadEmbeddedDefaultIR (bool synchronous);

    /** Loads a room IR straight into the engine (offline paths, so a bounce head
        never renders through a stale IR). If the audio thread is mid-crossfade
        the engine refuses; the IR then goes through the render thread instead of
        being dropped. */
    void loadRoomIRNow (const juce::AudioBuffer<float>& ir, double irSampleRate, float crossfadeMs);
    void updateDryDelayToMatchConvolutionLatency();
    static juce::String sceneNameToPresetId (const juce::String& sceneName);

    /** Re-arms the convolver with the correct IR for the CURRENT live scene
        without touching the scene itself: the R8 cached IR when its signature
        matches, else the preset's baked IR (plus a background re-render if the
        scene has real edits). Used on re-prepare, where reloading the preset
        outright would wipe restored/live edits. */
    void rearmEngineForCurrentScene (bool synchronous = false);

    /** Full-quality synchronous trace of the live scene into a room IR (message
        thread). Used by the offline path and Save-As. Empty on failure. */
    juce::AudioBuffer<float> renderLiveSceneIR() const;

    /** Offline determinism (isNonRealtime): after all IRs are loaded DIRECTLY into
        the engines, pump the chain on silence so juce::dsp::Convolution installs
        every pending engine and the crossfades finish BEFORE the first real block —
        otherwise a faster-than-realtime bounce renders its head dry / through the
        wrong IR. Blocking here is safe: no audio thread runs during prepareToPlay. */
    void warmUpChainOffline();

    /** Applies an edit to the live scene under presetLock, refreshes the distance
        model from the mic-array centre, and requests a re-render. */
    void mutateSceneAndRender (const std::function<void (Worldizer::Scene&)>& edit,
                               bool fullQuality, float crossfadeMs);
    /** Recomputes the distance model + smoother targets from a source/centre spacing. */
    void updateDistanceFromSpacing (float distanceMeters);

    /** Processes ONE chunk (already <= the prepared capacity) of the worldizing
        chain, in place, with a click-free bypass crossfade. processBlock slices
        the host buffer into capacity-sized chunks and calls this per slice, so no
        inner scratch buffer ever has to grow on the audio thread. */
    void processChunk (juce::AudioBuffer<float>& buffer);

    // The one default room: what a fresh instance opens with, what currentPresetId
    // starts as, and the fallback when a restored session names a missing preset.
    // "hallway" is the archetypal worldizing space: obviously a real room, but
    // moderate enough not to swamp the source. Any directory name under
    // Resources/Presets/ (minus the .wzpreset suffix) is valid.
    static constexpr const char* kDefaultPreset = "hallway";

    Worldizer::ConvolutionEngine convolution { roomLatencyForTesting().load() };
    std::unique_ptr<Worldizer::PresetManager> presetManager;
    std::unique_ptr<Worldizer::RenderThread> renderThread;

    // Cached full-quality IR of the current EDITED scene, persisted in plugin
    // state so restoring an edited session loads instead of re-rendering (R8).
    // Guarded by presetLock.
    Worldizer::RenderThread::RenderedIR cachedEditedIR;

    juce::dsp::Gain<float> inputGain, outputGain;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> mixSmoothed;

    std::atomic<float>* bypassValue     = nullptr;
    std::atomic<float>* inputGainValue  = nullptr;
    std::atomic<float>* outputGainValue = nullptr;
    std::atomic<float>* mixValue        = nullptr;
    juce::AudioParameterBool* bypassParam = nullptr;

    // Click-free bypass: the wet chain always runs (so the convolvers keep
    // advancing — no stale tail rings out on un-bypass, and IR swaps are still
    // consumed while bypassed); the output crossfades between the processed
    // signal and the un-processed input over ~8 ms. Audio-thread only.
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> bypassSmoothed;
    juce::AudioBuffer<float> bypassScratch; // per-chunk un-processed reference
    int preparedCapacity = 8192;            // scratch length
    // processBlock and the offline warm-up hand the chain chunks no larger than the block size
    // the convolvers were prepared for: juce::dsp::Convolution writes past its buffers when given
    // more (an offline bounce used to crash in warmUpChainOffline, which fed it 8192 at a time).
    int preparedBlockSize = 512;

    // Output clip/ceiling indicator (UX): set true (audio thread) whenever the
    // safety ceiling actually catches a sample; polled + cleared by the editor.
    std::atomic<bool> ceilingActive { false };
public:
    /** True if the output soft-clip ceiling caught audio recently. The editor
        polls this to light a clip indicator, then clears it. */
    bool getAndClearCeilingActive() noexcept { return ceilingActive.exchange (false); }

    /** Tests only: processors constructed while this is above 0 give the room convolver that
        fixed delay, so a test can prove the delay is reported and that host bypass keeps it.
        Shipping builds never set it (Worldizer's convolvers are zero-latency). */
    static std::atomic<int>& roomLatencyForTesting() { static std::atomic<int> samples { 0 }; return samples; }

    /** The default room's preset id (kDefaultPreset), for the editor's delete flow. */
    static juce::String getDefaultPresetId() { return kDefaultPreset; }

    /** Highest input / output sample magnitude (linear) since the last call. The audio thread
        raises them (lock-free); the editor's level meters read and reset them. */
    float getAndResetInputPeak() noexcept  { return inputPeak.exchange (0.0f); }
    float getAndResetOutputPeak() noexcept { return outputPeak.exchange (0.0f); }

    /** Counts blocks with sound in them (input or output above -80 dBFS), so live-sound
        displays can rest in silence (zqsfx_ui resting displays). Outlives the editor. */
    zqsfx::ui::ActivityFlag activity;
private:
    static void raisePeak (std::atomic<float>& peak, float v) noexcept
    {
        auto prev = peak.load (std::memory_order_relaxed);
        while (v > prev && ! peak.compare_exchange_weak (prev, v, std::memory_order_relaxed)) {}
    }
    std::atomic<float> inputPeak { 0.0f }, outputPeak { 0.0f };

    mutable juce::CriticalSection presetLock;
    std::atomic<int> sceneRevision { 0 };
    juce::String currentPresetId { kDefaultPreset };
    std::optional<Worldizer::WzPresetIO::Loaded> currentPresetMetadata;
    std::atomic<bool> sidebarCollapsed { false };
    std::atomic<int>  editorWidth { 0 };
    std::atomic<int>  editorHeight { 0 };
    std::atomic<bool> dirtyFlag { false };
    // True once the current preset's brush shell was converted to a sector.
    // Persisted in state: on restore the freshly-loaded preset still HAS its
    // shell brushes, which must be stripped before the restored sector is
    // overlaid (else the walls double up acoustically).
    std::atomic<bool> shellConverted { false };

    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::None> dryDelay { 8192 };
    // The bypass reference is delayed by the same reported latency as the dry path, so host
    // bypass (which runs processBlock with the bypass parameter on: getBypassParameter) keeps
    // the plugin's delay and the track never jumps in time (audit M18; HOUSE.md Bypass).
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::None> bypassDelay { 8192 };
    int currentDryDelaySamples = 0;

    // === Distance model (Slice 4.5) — wet-path only ===
    // The room IR is distance-independent; these add the time-of-flight pre-delay
    // and the inverse-distance level to the WET signal, driven by source/mic spacing.
    Worldizer::DistanceModel distanceModel;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Lagrange3rd> wetPreDelay { 1 << 16 };
    // SmoothedValue is NOT thread-safe, so the message thread only writes the
    // atomic *targets*; the audio thread applies them via setTargetValue at the
    // top of processBlock.
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>         preDelaySmoothed;   // audio thread only
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> attenuationSmoothed; // audio thread only
    std::atomic<float> preDelaySamplesTarget { 0.0f };
    std::atomic<float> attenuationTarget { 1.0f };
    std::atomic<float> currentDistanceMeters { 1.0f };

    juce::AudioBuffer<float> dryScratch;
    std::vector<float>       mixRamp;
    std::vector<float>       attenRamp;
    std::vector<float>       bypassRamp;

    // Built-in audition test signals (generated in prepareToPlay).
    void generateTestSignals (double sampleRate);
    static constexpr int kNumTestSignals = 4;
    std::array<juce::AudioBuffer<float>, (size_t) kNumTestSignals> testSignals;
    std::atomic<int> testSignalRequested { -1 };
    int activeTestSignal = -1;  // audio-thread only
    int testSignalPos    = 0;   // audio-thread only

    std::atomic<bool> prepared { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WorldizerAudioProcessor)
};
