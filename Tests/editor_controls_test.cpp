/**
    EditorControlsTest -- every rotary in the plugin editor has the house control behaviour.

    Opens the real editor headlessly (no window server needed on macOS, the same way
    worldizer_ui_snapshot does) and walks its component tree. Every juce::Slider in it must be
    a zqsfx::ui::Dial (keyboard focus, focus ring, Shift+arrow fine step) and must return to its
    default on a double-click. The slider list is checked as a whole, so a ninth slider added
    later without the house type fails here instead of shipping mouse-only.

      * focus:   the Dial wants keyboard focus and draws a focus outline.
      * default: double-click return is on and holds the real default. The six parameter-bound
                 knobs are compared with the parameter's own default; XY Angle and Rotate are not
                 parameters, so they are compared with the scene model's defaults (MicArray's
                 90 degree capsule angle, MicNode's default facing -X = azimuth 180).
      * keys:    on the parameter-bound knobs, Up moves the value, Shift+Up never moves it further
                 than Up, and a real double-click puts the parameter back at its default.
      * typing:  every parameter-bound Dial knows its parameter (zqsfx_ui 0.7.0 ValueEntry), and a
                 typed value lands on the parameter inside one begin/end gesture, so the host
                 records it. XY Angle and Rotate type straight into the slider.
      * About:   the House About box (zqsfx_ui AboutBox) opens from the logo with Worldizer's
                 name, version, live delay row and the old box's credit lines; the Update notice
                 id is "worldizer" (switched off here so the test makes no web request).

    Before the house control was adopted the sliders were plain juce::Slider members, which
    refuse keyboard focus, so this test fails on that code. Returns 0 on pass / nonzero on
    fail (CTest); 77 (skipped) off macOS, where a headless editor needs a display server.
*/
#include <JuceHeader.h>
#include <cmath>
#include <iostream>
#include <vector>
#include "../Source/Plugin/PluginProcessor.h"
#include "../Source/Plugin/PluginEditor.h"
#include "../Source/Model/MicArray.h"
#include "../Source/Model/MicNode.h"

namespace
{
int failures = 0;

void check (bool condition, const juce::String& what)
{
    std::cout << (condition ? "  PASS: " : "  FAIL: ") << what << std::endl;
    if (! condition)
        ++failures;
}

void collectSliders (juce::Component& c, std::vector<juce::Slider*>& out)
{
    if (auto* s = dynamic_cast<juce::Slider*> (&c))
        out.push_back (s);

    // Includes hidden children: XY Angle and Rotate are shown only for some mic setups.
    for (auto* child : c.getChildren())
        collectSliders (*child, out);
}

// Every focusable descendant (not the editor itself) must show a keyboard focus ring, unless it
// draws its own and says so with zqsfx::ui::ownFocusRingProperty.
void collectFocusable (juce::Component& c, int& focusable, std::vector<juce::String>& missing)
{
    for (auto* child : c.getChildren())
    {
        if (child->getWantsKeyboardFocus())
        {
            ++focusable;
            if (! child->hasFocusOutline() && ! child->getProperties().contains (zqsfx::ui::ownFocusRingProperty))
                missing.push_back (child->getTitle().isNotEmpty() ? child->getTitle() : child->getName() + " (" + juce::String (typeid (*child).name()) + ")");
        }
        collectFocusable (*child, focusable, missing);
    }
}

bool near (double a, double b) { return std::abs (a - b) < 1.0e-4; }

/** Counts the host gestures one parameter sends (what a DAW's automation recording sees). */
struct GestureCounter : juce::AudioProcessorListener
{
    GestureCounter (juce::AudioProcessor& p, int index) : processor (p), paramIndex (index) { processor.addListener (this); }
    ~GestureCounter() override { processor.removeListener (this); }
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
    void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int i) override { if (i == paramIndex) ++begins; }
    void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int i) override   { if (i == paramIndex) ++ends; }
    juce::AudioProcessor& processor;
    int paramIndex, begins = 0, ends = 0;
};

struct Expected
{
    const char* title;
    const char* paramId;   // nullptr: not a plugin parameter, default comes from the scene model
};

// The user-facing sliders in the editor. Titles are the accessible names the editor sets.
const Expected kSliders[] = {
    { "Input Gain",  "inputGain" },
    { "Mix",         "mix" },
    { "Output Gain", "outputGain" },
    { "XY Angle",    nullptr },
    { "Rotate",      nullptr },
};
}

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

    // processor declared before editor: the editor is destroyed first.
    WorldizerAudioProcessor processor;
    std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());

    if (editor == nullptr)
    {
        std::cout << "  FAIL: createEditor returned null\n";
        return 1;
    }

    // The plugin window must accept keys, or typing into a knob never works inside a host
    // (FALSE: the VST3 window drops keys and the AU view refuses focus).
   #if defined (JucePlugin_EditorRequiresKeyboardFocus) && JucePlugin_EditorRequiresKeyboardFocus
    check (true, "the plugin window takes keyboard focus in a host (EDITOR_WANTS_KEYBOARD_FOCUS TRUE)");
   #else
    check (false, "the plugin window takes keyboard focus in a host (EDITOR_WANTS_KEYBOARD_FOCUS TRUE)");
   #endif

    std::vector<juce::Slider*> sliders;
    collectSliders (*editor, sliders);

    check (sliders.size() == std::size (kSliders),
           "the editor holds exactly " + juce::String ((int) std::size (kSliders)) + " sliders (found "
               + juce::String ((int) sliders.size()) + ")");

    // Defaults for the two sliders that are not parameters, taken from the model.
    const double modelXYAngle = (double) Worldizer::MicArray().getXYAngleDegrees();
    const auto facing = Worldizer::MicNode().getOrientation();
    double modelAzimuth = juce::radiansToDegrees (std::atan2 ((double) facing.y, (double) facing.x));
    if (modelAzimuth < 0.0) modelAzimuth += 360.0;

    for (const auto& e : kSliders)
    {
        std::cout << e.title << "\n";

        juce::Slider* s = nullptr;
        for (auto* candidate : sliders)
            if (candidate->getTitle() == e.title)
                s = candidate;

        check (s != nullptr, juce::String (e.title) + ": slider found by its accessible title");
        if (s == nullptr)
            continue;

        auto* dial = dynamic_cast<zqsfx::ui::Dial*> (s);
        check (dial != nullptr, "is a zqsfx::ui::Dial");
        check (s->getWantsKeyboardFocus(), "wants keyboard focus");
        check (s->hasFocusOutline(), "draws a focus outline");
        check (s->isDoubleClickReturnEnabled(), "double-click return is enabled");

        const double expectedDefault = e.paramId != nullptr
            ? (double) processor.apvts.getParameter (e.paramId)->convertFrom0to1 (
                  processor.apvts.getParameter (e.paramId)->getDefaultValue())
            : (juce::String (e.title) == "XY Angle" ? modelXYAngle : modelAzimuth);

        check (near (s->getDoubleClickReturnValue(), expectedDefault),
               "double-click value " + juce::String (s->getDoubleClickReturnValue(), 4)
                   + " equals the default " + juce::String (expectedDefault, 4));

        if (e.paramId == nullptr)
            for (const double v : { s->getMinimum(), 90.0, 135.0, s->getMaximum() })
                check (near (s->getValueFromText (s->getTextFromValue (v)), v),
                       "its readout \"" + s->getTextFromValue (v) + "\" reads back as " + juce::String (v, 0));

        if (e.paramId == nullptr || dial == nullptr)
            continue;   // XY Angle / Rotate would re-render the scene; their wiring is checked above

        auto* param = processor.apvts.getParameter (e.paramId);

        // Typing a value (House: right-click "Type a value..." / Return). The Dial must know its
        // parameter, or the host never sees a gesture and automation recording misses the change.
        check (dial->valueEntry.hasParameter(), "the Dial knows its parameter (typed values reach the host)");
        // Typing back the knob's own readout must give the value it shows (SK4n: a readout
        // formatted only in the editor made "50" type in as 100 %). Compared with the value the
        // readout was made from, never with the parse of the same text.
        for (const double fraction : { 0.0, 0.1, 0.25, 0.5, 0.9, 1.0 })
        {
            const double target = s->getMinimum() + fraction * (s->getMaximum() - s->getMinimum());
            s->setValue (fraction < 0.5 ? s->getMaximum() : s->getMinimum(), juce::sendNotificationSync);
            auto typed = s->getTextFromValue (target);
            const double shown = s->snapValue (target, juce::Slider::notDragging);
            if (! typed.containsAnyOf ("0123456789"))
            {
                // Bed's bottom readout is "Off". zqsfx_ui 0.7.0's ValueEntry refuses text with no
                // digit (module finding F7), so typing "Off" leaves the knob where it was; typing
                // the number behind it is the way there.
                const double before = s->getValue();
                check (! dial->valueEntry.applyText (typed) && near (s->getValue(), before),
                       "typing \"" + typed + "\" is refused and leaves the knob alone (module F7)");
                typed = juce::String (shown, 1);
            }
            GestureCounter gestures (processor, param->getParameterIndex());
            const bool accepted = dial->valueEntry.applyText (typed);
            const double landed = param->convertFrom0to1 (param->getValue());
            const bool ok = accepted && std::abs (landed - shown) <= 0.5 * s->getInterval() + 1.0e-3
                            && gestures.begins == 1 && gestures.ends == 1;
            check (ok, "typing its readout \"" + typed + "\" lands on " + juce::String (shown, 2)
                           + " as one host gesture (got " + juce::String (landed, 2) + ", accepted "
                           + (accepted ? "yes" : "no") + ", gestures " + juce::String (gestures.begins)
                           + "/" + juce::String (gestures.ends) + ")");
        }
        // The host's own text entry (Live, REAPER) goes through the parameter, not the knob.
        for (const float norm : { 0.0f, 0.1f, 0.25f, 0.5f, 0.9f, 1.0f })
        {
            const auto text = param->getText (norm, 64);
            const double want = param->convertFrom0to1 (norm);
            const double got  = param->convertFrom0to1 (param->getValueForText (text));
            check (std::abs (got - want) <= 0.5 * s->getInterval() + 1.0e-3,
                   "the host reading back \"" + text + "\" gets " + juce::String (want, 2)
                       + " (got " + juce::String (got, 2) + ")");
        }
        const auto key = [&] (int code, juce::ModifierKeys mods) { s->keyPressed (juce::KeyPress (code, mods, 0)); };

        // Start away from both ends so Up and Down have room.
        s->setValue (s->getMinimum() + 0.4 * (s->getMaximum() - s->getMinimum()), juce::sendNotificationSync);

        const double v0 = s->getValue();
        key (juce::KeyPress::upKey, {});
        const double coarse = s->getValue() - v0;
        check (coarse > 0.0, "Up arrow raises the value");

        const double v1 = s->getValue();
        key (juce::KeyPress::upKey, juce::ModifierKeys::shiftModifier);
        const double fine = s->getValue() - v1;
        // These parameters are stepped (interval 0.1), so zqsfx_ui's Dial makes Shift+Up move one
        // interval, the finest step the control can take (a tenth would be snapped away). Shift+Up
        // must move, and never further than Up (equal up to the parameter's float storage, which
        // rounds a 0.1 step to 0.0999985 or 0.100002 near -60 dB).
        check (fine > 0.0, "Shift+Up moves the value");
        check (fine <= coarse + 0.01 * s->getInterval(), "Shift+Up never raises it by more than Up");

        // A real double-click: the argument is unused by Slider, any event will do.
        const auto now = juce::Time::getCurrentTime();
        juce::MouseEvent click (juce::Desktop::getInstance().getMainMouseSource(), {}, {}, 0.0f, 0.0f, 0.0f, 0.0f,
                                0.0f, s, s, now, {}, now, 2, false);
        s->mouseDoubleClick (click);
        check (near (s->getValue(), expectedDefault), "double-click returns the knob to its default");
        check (near (param->convertFrom0to1 (param->getValue()), expectedDefault),
               "the parameter follows the double-click");
    }

    int focusable = 0;
    std::vector<juce::String> missingRing;
    collectFocusable (*editor, focusable, missingRing);
    std::cout << "focusable controls: " << focusable << "\n";
    check (focusable > 0, "the editor holds focusable controls");
    for (const auto& name : missingRing)
        std::cout << "    no focus ring: " << name << "\n";
    check (missingRing.empty(), "every focusable control shows a keyboard focus ring (or draws its own)");

 // ---- Level meters (audit N5) ----
    std::cout << "Level meters\n";
    {
        Worldizer::LevelMeters* meters = nullptr;
        for (auto* child : editor->getChildren())
            if (auto* m = dynamic_cast<Worldizer::LevelMeters*> (child))
                meters = m;
        check (meters != nullptr && meters->isVisible(), "the editor shows the IN / OUT meters");
        if (meters != nullptr)
        {
            processor.prepareToPlay (48000.0, 512);
            juce::AudioBuffer<float> block (2, 512);
            block.clear();
            block.setSample (0, 10, 0.5f);
            juce::MidiBuffer midi;
            processor.processBlock (block, midi);
            // The wet sound arrives after the source-to-mic travel time, a few blocks later.
            for (int i = 0; i < 20; ++i)
            {
                block.clear();
                processor.processBlock (block, midi);
            }
            meters->tickForTesting();
            check (std::abs (meters->getInputDb() - juce::Decibels::gainToDecibels (0.5f)) < 0.01f,
                   "a 0.5 peak shows as " + juce::String (meters->getInputDb(), 2) + " dB on IN (-6.02 expected)");
            check (meters->getOutputDb() > -60.0f, "OUT moves with the processed sound");
            const float before = meters->getInputDb();
            meters->tickForTesting(); // silence since: the bar falls, it does not drop to the floor
            check (meters->getInputDb() < before && meters->getInputDb() > before - 1.0f,
                   "the bar falls back gradually (" + juce::String (meters->getInputDb(), 2) + " dB after one tick)");
            processor.releaseResources();
        }
    }

 // ---- The House About box ----
    std::cout << "About box\n";
    if (auto* wz = dynamic_cast<WorldizerAudioProcessorEditor*> (editor.get()))
    {
        const auto info = wz->makeAboutInfo();
        check (info.productName == "Worldizer" && info.version == JucePlugin_VersionString,
               "About names Worldizer " + info.version);
        check (info.processor == &processor, "About reads the delay from this processor");
        check (info.credits.contains ("Built with JUCE.")
                   && info.credits.contains ("Fonts: Barlow Condensed, VT323, IBM Plex Mono (SIL OFL).")
                   && info.credits.contains ("Knobs: CC0 designs from the g200kg KnobGallery."),
               "About keeps the old box's three credit lines");
        check (info.sourceUrl == "https://github.com/themightyzq/worldizer", "About links the source code");
        check (juce::String (Worldizer::kUpdateProductId) == "worldizer", "the Update notice id is \"worldizer\"");
        check (info.productId.isEmpty(), "with update checks switched off (tests) the About box has no Update panel");

        editor->setSize (Worldizer::kDefaultWindowWidth, Worldizer::kDefaultWindowHeight);
        juce::Button* logoButton = nullptr;
        for (auto* child : editor->getChildren())
            if (auto* b = dynamic_cast<zqsfx::ui::LogoMark*> (child))
                logoButton = b;
        check (logoButton != nullptr, "the header holds the ZQ SFX mark");
        // The mark's own click handler (triggerClick would post it to a message loop this
        // console test does not run).
        if (logoButton != nullptr && logoButton->onClick)
            logoButton->onClick();
        zqsfx::ui::AboutBox* box = nullptr;
        for (auto* child : editor->getChildren())
            if (auto* b = dynamic_cast<zqsfx::ui::AboutBox*> (child))
                box = b;
        check (box != nullptr, "clicking the mark opens the House About box over the editor");
        if (box != nullptr)
            box->close();
    }
    else
    {
        check (false, "the editor is a WorldizerAudioProcessorEditor");
    }

    std::cout << (failures == 0 ? "EditorControlsTest: PASS\n" : "EditorControlsTest: FAIL\n");
    return failures == 0 ? 0 : 1;
#endif
}
