/**
    PresetLibraryTest -- saving over, deleting and stepping through user presets.

      1. A failed save keeps the old preset (audit M3). Save used to delete the old bundle
         before it checked or wrote anything, so a save that then failed ("scene is too complex",
         a write error) left nothing. Here a preset is saved, the scene is made too complex to
         render, and saving over the same name must fail with the old preset intact and no
         half-written folder left behind. A save that succeeds must replace the old one.
         A save into a folder that cannot be written fails with the old preset intact, and an
         interrupted save (the old bundle moved aside, the new one never moved in) is repaired
         on the next start.
      2. Delete (audit N6): a user preset goes to the Trash (a stand-in here), the open room
         falls back to the default room when the deleted preset was the one open, a Trash that
         refuses leaves the preset where it was, and factory presets cannot be deleted. The
         Delete button is enabled for user presets only.
      3. Previous / next (audit N6): stepping loads the neighbouring preset in list order and
         wraps at both ends.

    Every file lives in a temporary folder (PresetManager::setUserPresetsFolderForTesting) and
    the Trash is replaced, so the user's real presets and Trash are never touched. Opens the real
    processor and editor headlessly: returns 77 (skipped) off macOS, 0 on pass, 1 on fail.
*/
#if defined (__APPLE__)
 #include <CoreFoundation/CoreFoundation.h> // before JUCE: MacTypes.h's Point clashes with juce::Point
#endif
#include <JuceHeader.h>
#include <iostream>
#include "../Source/Plugin/PluginProcessor.h"
#include "../Source/Plugin/PluginEditor.h"
#include "../Source/UI/PresetBrowser.h"

namespace
{
int failures = 0;

void check (bool condition, const juce::String& what)
{
    std::cout << (condition ? "  PASS: " : "  FAIL: ") << what << std::endl;
    if (! condition)
        ++failures;
}

juce::String descriptionOf (const juce::File& bundle)
{
    juce::String err;
    auto meta = Worldizer::WzPresetIO::readMetadataOnly (bundle, err);
    return meta.has_value() ? meta->description : juce::String ("<unreadable: " + err + ">");
}

/** Anything a save left behind that is not a finished .wzpreset bundle. */
int strayEntries (const juce::File& folder)
{
    int n = 0;
    for (const auto& f : folder.findChildFiles (juce::File::findFilesAndDirectories, false, "*", juce::File::FollowSymlinks::no))
        if (! f.getFileName().endsWithIgnoreCase (".wzpreset"))
            ++n;
    return n;
}

template <typename T>
T* findChild (juce::Component& c)
{
    if (auto* t = dynamic_cast<T*> (&c))
        return t;
    for (auto* child : c.getChildren())
        if (auto* found = findChild<T> (*child))
            return found;
    return nullptr;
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
} // namespace

int main()
{
#if ! JUCE_MAC
    std::cout << "SKIP: the headless editor needs a window server off macOS\n";
    return 77;
#else
    juce::ScopedJuceInitialiser_GUI gui;
    WorldizerAudioProcessorEditor::updateCheckAllowed() = false; // no web request from a test

    const auto root = juce::File::createTempFile ("worldizer-preset-test");
    root.createDirectory();
    const auto folder = root.getChildFile ("Presets");
    Worldizer::PresetManager::setUserPresetsFolderForTesting (folder);

    juce::Array<juce::File> trashed;
    bool trashWorks = true;
    Worldizer::PresetManager::setTrashFunctionForTesting ([&] (const juce::File& f)
    {
        if (! trashWorks)
            return false;
        trashed.add (f);
        return f.deleteRecursively();
    });

    {
        // processor before editor: the editor is destroyed first.
        WorldizerAudioProcessor processor;
        std::unique_ptr<juce::AudioProcessorEditor> base (processor.createEditor());
        auto* editor = dynamic_cast<WorldizerAudioProcessorEditor*> (base.get());
        check (editor != nullptr, "the editor opens");
        if (editor == nullptr)
            return 1;
        auto* browser = findChild<Worldizer::PresetBrowser> (*editor);
        check (browser != nullptr, "the editor holds the preset browser");
        if (browser == nullptr)
            return 1;

        juce::String err;
        const auto keepDir = folder.getChildFile ("keep_me.wzpreset");

        // ---- 1. A failed save keeps the old preset ----
        std::cout << "\n[1] Saving over a preset" << std::endl;
        check (processor.saveCurrentSceneAsPreset ("Keep Me", "Indoor", "first version", {}, true, err),
               "the first save works (" + err + ")");
        check (keepDir.isDirectory() && descriptionOf (keepDir) == "first version", "the preset is on disk");

        const auto normalScene = processor.getCurrentScene();
        auto tooComplex = normalScene;
        for (int i = 0; i <= Worldizer::kMaxTraceBrushes; ++i)
            tooComplex.addBrush (Worldizer::Brush ("b" + juce::String (i), Worldizer::Vec3 { 0.0f, 0.0f, 0.0f },
                                                   Worldizer::Vec3 { 0.1f, 0.1f, 0.1f }));
        processor.applyEditedSceneNoRender (tooComplex);
        err.clear();
        check (! processor.saveCurrentSceneAsPreset ("Keep Me", "Indoor", "second version", {}, true, err),
               "saving a scene that is too complex fails (" + err + ")");
        check (keepDir.isDirectory() && descriptionOf (keepDir) == "first version",
               "the old preset is still there, unchanged");
        check (strayEntries (folder) == 0, "nothing half-written is left in the folder");

        processor.applyEditedSceneNoRender (normalScene);
        err.clear();
        check (processor.saveCurrentSceneAsPreset ("Keep Me", "Indoor", "second version", {}, true, err),
               "saving over it with a good scene works (" + err + ")");
        check (descriptionOf (keepDir) == "second version", "the new version replaced the old one");
        check (strayEntries (folder) == 0, "no temporary folders are left after a good save");

        // A folder that cannot be written: the staged write fails, the old preset stays.
        folder.setReadOnly (true, false);
        err.clear();
        check (! processor.saveCurrentSceneAsPreset ("Keep Me", "Indoor", "third version", {}, true, err),
               "saving into a read-only folder fails (" + err + ")");
        folder.setReadOnly (false, false);
        check (descriptionOf (keepDir) == "second version" && strayEntries (folder) == 0,
               "the old preset is unchanged and nothing is left behind");

        // An interrupted save: the old bundle moved aside, the process died before the new one
        // moved in. The next first scan must put it back and clear the staging folder.
        {
            const auto recovery = root.getChildFile ("Recovery");
            recovery.createDirectory();
            const auto aside = recovery.getChildFile (Worldizer::PresetManager::replacedPrefix() + "token1");
            keepDir.copyDirectoryTo (aside);
            const auto staged = recovery.getChildFile (Worldizer::PresetManager::stagingPrefix() + "token2");
            staged.createDirectory();

            // Fresh temp folders may belong to a save running in another host right now.
            check (Worldizer::PresetManager::recoverInterruptedSaves (recovery) == 0
                       && aside.isDirectory() && staged.isDirectory(),
                   "temp folders from the last 10 minutes are left alone (another host may be saving)");

            const auto anHourAgo = juce::Time::getCurrentTime() - juce::RelativeTime::hours (1);
            aside.setLastModificationTime (anHourAgo);
            staged.setLastModificationTime (anHourAgo);
            const int restored = Worldizer::PresetManager::recoverInterruptedSaves (recovery);
            check (restored == 1 && recovery.getChildFile ("keep_me.wzpreset").isDirectory()
                       && descriptionOf (recovery.getChildFile ("keep_me.wzpreset")) == "second version",
                   "an interrupted save is repaired: the old preset is back under its own name");
            check (strayEntries (recovery) == 0, "and the half-written staging folder is gone");
        }

        // ---- 2. Delete ----
        std::cout << "\n[2] Delete" << std::endl;
        browser->refreshList();
        browser->setSelectedPresetId ("keep_me");
        auto* deleteButton = findButtonTitled (*editor, "Delete Preset");
        check (deleteButton != nullptr && deleteButton->isEnabled(), "Delete is enabled for a user preset");
        browser->setSelectedPresetId (WorldizerAudioProcessor::getDefaultPresetId());
        check (deleteButton != nullptr && ! deleteButton->isEnabled(), "Delete is disabled for a factory preset");

        err.clear();
        check (! processor.getPresetManager().deleteUserPreset (WorldizerAudioProcessor::getDefaultPresetId(), err),
               "a factory preset cannot be deleted (" + err + ")");

        processor.setCurrentPresetId ("keep_me");
        check (processor.getCurrentPresetId() == "keep_me", "the user preset is open");

        trashWorks = false;
        err.clear();
        check (! editor->deletePresetConfirmed ("keep_me", err), "a Trash that refuses fails the delete (" + err + ")");
        check (keepDir.isDirectory() && processor.getCurrentPresetId() == "keep_me",
               "and the preset stays, still open");

        trashWorks = true;
        err.clear();
        check (editor->deletePresetConfirmed ("keep_me", err), "deleting the open user preset works (" + err + ")");
        check (trashed.size() == 1 && trashed[0] == keepDir, "it went to the Trash, nowhere else");
        check (! keepDir.exists() && ! processor.getPresetManager().hasPreset ("keep_me"), "it is gone from the library");
        check (processor.getCurrentPresetId() == WorldizerAudioProcessor::getDefaultPresetId(),
               "the default room is open now");

        // ---- 3. Previous / next ----
        std::cout << "\n[3] Previous / next" << std::endl;
        const auto ids = processor.getPresetManager().getAvailablePresetIds();
        check (ids.size() >= 3, "the library lists at least three presets (" + juce::String (ids.size()) + ")");
        if (ids.size() >= 3)
        {
            browser->refreshList();
            browser->setSelectedPresetId (ids[1]);
            processor.setCurrentPresetId (ids[1]);
            check (browser->stepPreset (+1) == ids[2] && processor.getCurrentPresetId() == ids[2],
                   "Next opens the following preset (" + ids[2] + ")");
            check (browser->stepPreset (-1) == ids[1] && processor.getCurrentPresetId() == ids[1],
                   "Previous opens the one before (" + ids[1] + ")");
            browser->stepPreset (-1);
            check (browser->stepPreset (-1) == ids[ids.size() - 1], "Previous from the first wraps to the last");
            check (browser->stepPreset (+1) == ids[0], "Next from the last wraps to the first");
        }

        base.reset();
    }

    Worldizer::PresetManager::setTrashFunctionForTesting (nullptr);
    Worldizer::PresetManager::setUserPresetsFolderForTesting ({});
    root.deleteRecursively();

    std::cout << (failures == 0 ? "\nPresetLibraryTest: PASS\n" : "\nPresetLibraryTest: FAIL\n");
    return failures == 0 ? 0 : 1;
#endif
}
