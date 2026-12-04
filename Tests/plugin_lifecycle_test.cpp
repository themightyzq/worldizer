/**
    PluginLifecycleTest -- what a fresh plugin instance opens with, and what it shows.

      1. Default room (WZ-10): a fresh instance and the fallback after restoring a
         session whose preset no longer exists must land on the SAME room. They used to
         differ: the constructor opened "hallway" while the fallback used a second
         constant, "small_concrete_room".
      2. No false "rendering..." (WZ-12): a fresh instance, through the host's usual
         start-up (open the editor, prepareToPlay, process audio, save/restore state),
         must never raise the processor's rendering flag or show the editor's
         "rendering..." label. Shipped presets carry a pre-baked IR, so nothing on that
         path traces a scene. A sampler thread polls the flag every 0.2 ms so a short
         render cannot slip between checks.
      3. Save As dialog look: the dialog is its own desktop window, so it must be given
         the editor's WorldizerLookAndFeel (house focus outline on its text fields), and
         must let go of it if the plugin window closes while the dialog is still open.

    Opens the real processor and editor headlessly (the same wiring as EditorControlsTest).
    Returns 0 on pass / nonzero on fail (CTest); 77 (skipped) off macOS, where a headless
    editor needs a display server.
*/
#if defined (__APPLE__)
 #include <CoreFoundation/CoreFoundation.h> // before JUCE: MacTypes.h's Point clashes with juce::Point
#endif
#include <JuceHeader.h>
#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>
#include "../Source/Plugin/PluginProcessor.h"
#include "../Source/Plugin/PluginEditor.h"
#include "../Source/Shared/WorldizerLookAndFeel.h"

namespace
{
int failures = 0;

void check (bool condition, const juce::String& what)
{
    std::cout << (condition ? "  PASS: " : "  FAIL: ") << what << std::endl;
    if (! condition)
        ++failures;
}

juce::Button* findButtonTitled (juce::Component& c, const juce::String& title)
{
    if (auto* b = dynamic_cast<juce::Button*> (&c))
        if (b->getTitle() == title)
            return b;

    for (auto* child : c.getChildren())
        if (auto* found = findButtonTitled (*child, title))
            return found;

    return nullptr;
}

juce::Label* findLabelWithText (juce::Component& c, const juce::String& text)
{
    if (auto* l = dynamic_cast<juce::Label*> (&c))
        if (l->getText() == text)
            return l;

    for (auto* child : c.getChildren())
        if (auto* found = findLabelWithText (*child, text))
            return found;

    return nullptr;
}

/** Polls processor.isRendering() on its own thread and remembers if it was ever true. */
struct RenderingSampler
{
    explicit RenderingSampler (const WorldizerAudioProcessor& p)
        : thread ([this, &p]
          {
              while (! stop.load())
              {
                  if (p.isRendering())
                      seen.store (true);
                  std::this_thread::sleep_for (std::chrono::microseconds (200));
              }
          })
    {}

    ~RenderingSampler() { stop.store (true); thread.join(); }

    std::atomic<bool> stop { false }, seen { false };
    std::thread thread;
};

/** Runs fn on the message thread and waits for it (the test body runs on a worker
    thread while main() runs the real message loop, so timers and async updates fire). */
template <typename Fn>
void onMessageThread (Fn&& fn)
{
    juce::MessageManager::getInstance()->callFunctionOnMessageThread (
        [] (void* ctx) -> void* { (*static_cast<Fn*> (ctx))(); return nullptr; }, &fn);
}

/** Lets the message loop run for `ms` while this (worker) thread plays the host's audio
    thread when processAudio is set, and records whether the "rendering..." label was
    ever visible. */
void runFor (WorldizerAudioProcessor& p, juce::Label* indicator, bool processAudio,
             int ms, bool& labelSeen, int blockSize = 512)
{
    juce::AudioBuffer<float> buffer (2, blockSize);  // never above prepareToPlay's block size
    juce::MidiBuffer midi;
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;

    while (juce::Time::getMillisecondCounter() < end)
    {
        if (processAudio)
        {
            buffer.clear();
            p.processBlock (buffer, midi);
        }

        std::this_thread::sleep_for (std::chrono::milliseconds (5));

        bool visible = false;
        if (indicator != nullptr)
            onMessageThread ([&] { visible = indicator->isVisible(); });
        if (visible)
            labelSeen = true;
    }
}

juce::String stateWithPreset (WorldizerAudioProcessor& p, const juce::String& presetId)
{
    juce::MemoryBlock mb;
    p.getStateInformation (mb);
    auto xml = juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
    if (xml == nullptr)
        return {};
    xml->setAttribute ("currentPreset", presetId);
    return xml->toString();
}

void restoreFromXml (WorldizerAudioProcessor& p, const juce::String& xmlText)
{
    auto xml = juce::parseXML (xmlText);
    if (xml == nullptr)
        return;
    juce::MemoryBlock mb;
    juce::AudioProcessor::copyXmlToBinary (*xml, mb);
    p.setStateInformation (mb.getData(), (int) mb.getSize());
}

//==============================================================================
// Every function below runs on the worker thread. Processors and editors are created,
// queried for state and destroyed on the message thread, as a host does.
using ProcPtr = std::unique_ptr<WorldizerAudioProcessor>;
using EdPtr   = std::unique_ptr<juce::AudioProcessorEditor>;

ProcPtr makeProcessor()
{
    ProcPtr p;
    onMessageThread ([&] { p = std::make_unique<WorldizerAudioProcessor>(); });
    return p;
}

void destroy (ProcPtr& p, EdPtr& e)
{
    onMessageThread ([&] { e = nullptr; p = nullptr; });
}

juce::String presetIdOf (WorldizerAudioProcessor& p)
{
    juce::String id;
    onMessageThread ([&] { id = p.getCurrentPresetId(); });
    return id;
}

void defaultRoom()
{
    std::cout << "[1] A fresh instance and a failed restore open the same room" << std::endl;
    EdPtr noEditor;

    auto fresh = makeProcessor();
    const auto freshId = presetIdOf (*fresh);
    std::cout << "  (fresh instance opens '" << freshId << "')" << std::endl;
    check (freshId == "hallway", "a fresh instance opens the hallway (the room the task's Call chose)");

    // A session saved with a user preset that has since been deleted.
    juce::String session;
    onMessageThread ([&] { session = stateWithPreset (*fresh, "deleted_user_preset_that_does_not_exist"); });
    check (session.isNotEmpty(), "saved a session to restore");

    auto restored = makeProcessor();
    onMessageThread ([&] { restoreFromXml (*restored, session); });
    const auto restoredId = presetIdOf (*restored);
    check (restoredId == freshId,
           "the missing-preset fallback opens '" + restoredId
               + "', the same room as a fresh instance ('" + freshId + "')");

    destroy (fresh, noEditor);
    destroy (restored, noEditor);
}

void noFalseRenderingIndicator()
{
    std::cout << "\n[2] A fresh instance never shows \"rendering...\"" << std::endl;

    // Also checks the label in the same message-thread call that builds the editor, before
    // any editor timer can run: a label shown at construction is caught deterministically.
    auto openEditor = [] (WorldizerAudioProcessor& p, EdPtr& editor, bool& labelSeen) -> juce::Label*
    {
        juce::Label* indicator = nullptr;
        onMessageThread ([&]
        {
            editor.reset (p.createEditor());
            if (editor != nullptr)
                indicator = findLabelWithText (*editor, "rendering...");
            if (indicator != nullptr && indicator->isVisible())
                labelSeen = true;
        });
        return indicator;
    };

    // a) Editor opened before the host prepares (common on insert), then prepare + audio.
    {
        auto p = makeProcessor();
        EdPtr editor;
        bool labelSeen = false;
        {
            RenderingSampler sampler (*p);
            auto* indicator = openEditor (*p, editor, labelSeen);
            check (indicator != nullptr, "the editor has a \"rendering...\" label to watch");

            runFor (*p, indicator, false, 500, labelSeen);
            p->prepareToPlay (48000.0, 512);
            runFor (*p, indicator, true, 1500, labelSeen);

            check (! sampler.seen.load(), "editor first: the processor never reported a render");
            check (! labelSeen, "editor first: the \"rendering...\" label never appeared");
        }
        p->releaseResources();
        destroy (p, editor);
    }

    // b) Host prepares first, then the editor opens.
    {
        auto p = makeProcessor();
        EdPtr editor;
        bool labelSeen = false;
        {
            RenderingSampler sampler (*p);
            p->prepareToPlay (44100.0, 256);
            runFor (*p, nullptr, true, 300, labelSeen, 256);
            auto* indicator = openEditor (*p, editor, labelSeen);
            runFor (*p, indicator, true, 1500, labelSeen, 256);

            check (! sampler.seen.load(), "prepare first: the processor never reported a render");
            check (! labelSeen, "prepare first: the \"rendering...\" label never appeared");
        }
        p->releaseResources();
        destroy (p, editor);
    }

    // c) A session saved from an untouched instance, restored into a new one (reopening a project).
    {
        EdPtr editor;
        auto source = makeProcessor();
        juce::MemoryBlock mb;
        onMessageThread ([&] { source->getStateInformation (mb); });
        destroy (source, editor);

        auto p = makeProcessor();
        bool labelSeen = false;
        {
            RenderingSampler sampler (*p);
            onMessageThread ([&] { p->setStateInformation (mb.getData(), (int) mb.getSize()); });
            p->prepareToPlay (48000.0, 512);
            auto* indicator = openEditor (*p, editor, labelSeen);
            runFor (*p, indicator, true, 1500, labelSeen);

            check (! sampler.seen.load(), "restored default session: the processor never reported a render");
            check (! labelSeen, "restored default session: the \"rendering...\" label never appeared");
        }
        p->releaseResources();
        destroy (p, editor);
    }
}

void saveAsDialogLook()
{
    std::cout << "\n[3] The Save As dialog wears the house look" << std::endl;

    // a) Open it, check its look and its text fields' look, cancel it.
    {
        auto p = makeProcessor();
        EdPtr editor;
        bool opened = false, houseLook = false, fieldsHouseLook = false, released = false;

        onMessageThread ([&]
        {
            editor.reset (p->createEditor());
            if (auto* b = editor != nullptr ? findButtonTitled (*editor, "Save As") : nullptr)
                if (b->onClick) b->onClick();

            if (auto* w = dynamic_cast<juce::AlertWindow*> (juce::Component::getCurrentlyModalComponent()))
            {
                opened = true;
                houseLook = dynamic_cast<WorldizerLookAndFeel*> (&w->getLookAndFeel()) != nullptr;
                auto* te = w->getTextEditor ("name");
                fieldsHouseLook = te != nullptr && dynamic_cast<WorldizerLookAndFeel*> (&te->getLookAndFeel()) != nullptr;
                w->exitModalState (0);   // Cancel
            }
        });
        std::this_thread::sleep_for (std::chrono::milliseconds (200));   // modal callback runs async
        onMessageThread ([&] { released = juce::Component::getCurrentlyModalComponent() == nullptr; });

        check (opened, "Save As opens a dialog");
        check (houseLook, "the dialog uses WorldizerLookAndFeel (not JUCE's default)");
        check (fieldsHouseLook, "its text fields use WorldizerLookAndFeel, so they draw the house focus outline");
        check (released, "Cancel closes and deletes the dialog");
        destroy (p, editor);
    }

    // b) The plugin window closes while the dialog is still up: the dialog must not be left
    //    pointing at the editor's look (which dies with the editor) and must close later
    //    without crashing. JUCE holds a component's look by weak reference, so this passes
    //    even without the editor's explicit release; that release exists to keep Debug builds
    //    clear of ~LookAndFeel's "still in use" assertion, which this build does not compile.
    {
        auto p = makeProcessor();
        EdPtr editor;
        juce::Component::SafePointer<juce::AlertWindow> dialog;
        bool fellBack = false;

        onMessageThread ([&]
        {
            editor.reset (p->createEditor());
            if (auto* b = editor != nullptr ? findButtonTitled (*editor, "Save As") : nullptr)
                if (b->onClick) b->onClick();
            dialog = dynamic_cast<juce::AlertWindow*> (juce::Component::getCurrentlyModalComponent());
            editor = nullptr;
            fellBack = dialog != nullptr
                       && dynamic_cast<WorldizerLookAndFeel*> (&dialog->getLookAndFeel()) == nullptr;
            if (dialog != nullptr)
                dialog->exitModalState (0);
        });
        std::this_thread::sleep_for (std::chrono::milliseconds (200));
        bool gone = false;
        onMessageThread ([&] { gone = dialog == nullptr; });

        check (fellBack, "after the editor closes, the dialog no longer uses its (destroyed) look");
        check (gone, "the orphaned dialog still closes and is deleted");
        destroy (p, editor);
    }
}
} // namespace

int main()
{
#if ! JUCE_MAC
    std::cout << "SKIP: the headless editor needs a window server off macOS\n";
    return 77;
#else
    juce::ScopedJuceInitialiser_GUI gui;
    // No web request and nothing written to the shared ZQ SFX/Updates folder from a test.
    WorldizerAudioProcessorEditor::updateCheckAllowed() = false;
    // Never read or write the user's real preset folder from a test.
    const auto presetRoot = juce::File::createTempFile ("worldizer-test-presets");
    Worldizer::PresetManager::setUserPresetsFolderForTesting (presetRoot.getChildFile ("Presets"));
    const juce::ScopeGuard removePresetRoot { [presetRoot] { presetRoot.deleteRecursively(); } };

    // The test body runs on a worker thread; this thread runs the real message loop so
    // the processor's and editor's timers fire as they would in a host.
    // MessageManager::runDispatchLoop() returns at once in a console app (there is no
    // NSApplication), so pump the main CFRunLoop, which JUCE's message queue posts to.
    std::atomic<bool> done { false };
    std::thread worker ([&done]
    {
        defaultRoom();
        noFalseRenderingIndicator();
        saveAsDialogLook();
        done.store (true);
    });

    while (! done.load())
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.005, true);
    worker.join();

    std::cout << (failures == 0 ? "\nALL PASS\n" : "\n" + juce::String (failures) + " FAILURES\n");
    return failures == 0 ? 0 : 1;
#endif
}
