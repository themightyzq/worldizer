#pragma once

#include <JuceHeader.h>
#include <zqsfx_ui/zqsfx_ui.h>
#include "PluginProcessor.h"
#include "../Shared/WorldizerLookAndFeel.h"
#include "../UI/RoomView2D.h"
#include "../UI/PresetBrowser.h"
#include "../UI/EditorToolPalette.h"
#include "../UI/InspectorPanel.h"
#include "../UI/UndoStack.h"
#include "../UI/LevelMeters.h"

/**
    Worldizer — Slice 4 editor. Top-down RoomView2D centrepiece, collapsible preset
    browser sidebar, polished control row, header, and footer. 900x650 default,
    resizable 700x550..1400x1000.
*/
class WorldizerAudioProcessorEditor : public juce::AudioProcessorEditor,
                                      private juce::Timer
{
public:
    explicit WorldizerAudioProcessorEditor (WorldizerAudioProcessor&);
    ~WorldizerAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    void timerCallback() override;
    void onPresetSelected (const juce::String& presetId);
    void updateSubtitle();
    void syncMicControlsFromProcessor();   // combos / angle / rotate <- processor (no notify)
    void refreshRoomViewFromProcessor();    // roomView scene <- processor live scene
    void applyRotate (float azimuthDegrees, bool fullQuality); // Rotate knob -> selected directional element
    float currentRotateAzimuth() const;     // azimuth of the current Rotate target, degrees

    // === Edit mode (Slice 6a) ===
    void setEditMode (bool on);
    void onSaveAsButton();                     // shows the modal Save-As dialog
    void onRenameButton();                     // shows the modal Rename dialog (user presets only)
    void onDeleteButton();                     // asks, then moves the user preset to the Trash
public:
    /** Deletes a user preset (to the Trash) and, if it was the loaded one, opens the default
        room. What the Delete confirmation runs; public so tests can drive it without a dialog. */
    bool deletePresetConfirmed (const juce::String& presetId, juce::String& errorOut);
private:
    /** Gives a dialog (its own desktop window, so it does not inherit the editor's look)
        the editor's WorldizerLookAndFeel and house focus rings. Call before showing it and
        releaseDialog() before deleting it; the editor's destructor releases any still open. */
    void styleDialog (juce::AlertWindow& w);
    void releaseDialog (juce::AlertWindow& w);
    void handleInspectorEdit (std::function<void (Worldizer::Scene&)> mutator); // push undo + apply
    void confirmDiscardThenAsync (std::function<void()> onProceed);              // discard prompt
    void doUndo();
    void updateStatusBar();
    void showAboutBox();

public:
    /** What the House About box shows (credits, delay row, Update notice id). Public so tests
        can check it without opening a window. */
    zqsfx::ui::AboutInfo makeAboutInfo();

    /** Tests only: when false, no editor creates an Update notice (no web request, nothing written
        to the shared ZQ SFX/Updates folder) and the About box has no Update panel. zqsfx_ui 0.7.0
        offers products no other way to keep a headless test off the network. Default true. */
    static std::atomic<bool>& updateCheckAllowed() { static std::atomic<bool> allowed { true }; return allowed; }

private:

    WorldizerAudioProcessor& processorRef;
    WorldizerLookAndFeel lookAndFeel;
    juce::Array<juce::Component::SafePointer<juce::AlertWindow>> styledDialogs; // see styleDialog

    // Header
    juce::TextButton editButton { "Edit" };
    juce::TextButton bypassButton { "Bypass" };
    zqsfx::ui::LogoMark logo { "Worldizer" };   // far right of the header; the About-box trigger
    std::unique_ptr<zqsfx::ui::UpdateNotice> updateNotice; // the logo's "!" badge (after logo: destroyed first)
    juce::String subtitleText;

    // Sidebar + main view
    Worldizer::PresetBrowser presetBrowser;
    Worldizer::RoomView2D    roomView;

    // Control row 1: gain knobs + audition + indicator
    zqsfx::ui::Dial inputGainSlider, mixSlider, outputGainSlider;
    juce::Label  inputGainLabel, mixLabel, outputGainLabel;
    juce::TextButton clickButton { "Click" }, clicksButton { "Clicks" }, sweepButton { "Sweep" }, noiseButton { "Noise" };
    juce::Label  renderingIndicator;
    Worldizer::LevelMeters levelMeters { processorRef }; // IN / OUT, rests in silence (audit N5)

    // Control row 2: mic array configuration / pattern / XY angle / rotate
    juce::Label    micSectionLabel, micConfigLabel, micPatternLabel, xyAngleLabel, rotateLabel;
    juce::ComboBox micConfigCombo, micPatternCombo;
    zqsfx::ui::Dial xyAngleSlider, rotateSlider;

    // Footer
    juce::HyperlinkButton githubLink;

    juce::Rectangle<int> controlRowBounds;  // whole control area (rows 1+2)
    juce::Rectangle<int> knobRowBounds;     // row 1 only (cluster dividers)
    juce::Rectangle<int> micRowBounds;      // row 2 only (MIC section)
    bool positionsModified = false;
    int lastSceneRevision = -1; // editor-known scene revision; timer detects out-of-band changes
    bool shellJustConverted = false; // status-bar hint after entering edit mode on a brush preset
    int  clipHoldTicks = 0; // output ceiling caught audio; brief hold for the clip dot

    // === Edit-mode UI (Slice 6a) ===
    bool editMode = false;
    Worldizer::EditorToolPalette editorTools;
    Worldizer::InspectorPanel    inspector;
    Worldizer::UndoStack         undoStack;
    juce::Label                  statusBar;
    Worldizer::Scene             previousScene; // snapshot for the next undo push

    std::unique_ptr<juce::SliderParameterAttachment> inputGainAttach, mixAttach, outputGainAttach;
    std::unique_ptr<juce::ButtonParameterAttachment> bypassAttach;

    juce::TooltipWindow tooltipWindow { this, 500 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WorldizerAudioProcessorEditor)
};
