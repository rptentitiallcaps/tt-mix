#pragma once

// Interface of Bep Anh Trung 2, tab PAD: library (pack folders on this computer), sample view,
// the selected pad as a device (lid closed: 4 big knobs, lid open: everything), 4x4 pads in 8
// banks, and the "Nau nhanh" (quick cook) overlay that builds a bank from the user's packs.
// Text on screen: names and values only, no instructions.

#include "dsp/FolderTree.h"
#include "dsp/GenrePresets.h"
#include <set>
#include "Recipes.h"
#include "SamplerPages.h"
#include "SamplerProcessor.h"
#include "ui/DeviceStyle.h"

namespace ttmix::sampler
{
class SamplerEditor;

// A knob bound to one field of the selected pad.
class PadKnob : public juce::Component
{
public:
    using Getter = std::function<double (const PadSettings&)>;
    using Setter = std::function<void (PadSettings&, double)>;

    PadKnob (const juce::String& caption, double lo, double hi, double mid, double step, const juce::String& suffix,
             Getter, Setter);

    void refresh (const PadSettings&);
    void resized() override;

    std::function<void (Setter)> onEdit; // set by the panel: applies the setter to the selected pad
    juce::Slider slider;

private:
    juce::Label caption;
    Getter get;
    Setter set;
    bool updating = false;
};

// A button that also takes a sound dropped on it (from the list or from Explorer).
class DropButton : public juce::TextButton, public juce::DragAndDropTarget, public juce::FileDragAndDropTarget
{
public:
    using juce::TextButton::TextButton;
    std::function<void (const juce::StringArray&)> onDrop; // sounds and folders
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override { setHover (true); }
    void itemDragExit (const SourceDetails&) override { setHover (false); }
    void itemDropped (const SourceDetails&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { setHover (true); }
    void fileDragExit (const juce::StringArray&) override { setHover (false); }
    void filesDropped (const juce::StringArray&, int, int) override;
    void paintOverChildren (juce::Graphics&) override;

private:
    void setHover (bool on) { hover = on; repaint(); }
    bool hover = false;
};

// The keys' own sound, shown under the pads: drop a sound here for the keys (MIDI, letter keys).
class KeysSoundBox : public juce::Component, public juce::DragAndDropTarget, public juce::FileDragAndDropTarget,
                     public juce::SettableTooltipClient
{
public:
    explicit KeysSoundBox (SamplerEditor&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override { hover = true; repaint(); }
    void itemDragExit (const SourceDetails&) override { hover = false; repaint(); }
    void itemDropped (const SourceDetails&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { hover = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { hover = false; repaint(); }
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    SamplerEditor& editor;
    bool hover = false;
};

class PadButton : public juce::Component, public juce::DragAndDropTarget, public juce::FileDragAndDropTarget,
                  public juce::TooltipClient
{
public:
    explicit PadButton (SamplerEditor&);
    juce::String getTooltip() override;   // its computer key, when there is one

    void setPad (int index) { pad = index; repaint(); }
    int getPad() const noexcept { return pad; }
    void setLevel (float);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override { hover = true; repaint(); }
    void itemDragExit (const SourceDetails&) override { hover = false; repaint(); }
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { hover = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { hover = false; repaint(); }

private:
    SamplerEditor& editor;
    int pad = 0;
    float level = 0.0f;
    bool hover = false, held = false;
};

class WaveView : public juce::Component
{
public:
    explicit WaveView (SamplerEditor&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> plotArea() const;
    SamplerEditor& editor;
    int dragging = 0; // 1 = start, 2 = end
};

// Pack folders as a tree (with sound counts), each pack switched on or off, and the user's
// collections. A click on a folder or collection shows only its sounds.
class FolderTree : public juce::Component,
                   public juce::DragAndDropTarget,
                   public juce::FileDragAndDropTarget
{
public:
    explicit FolderTree (SamplerEditor& e) : editor (e) {}
    void rebuild();                 // the library, its settings or the filter changed
    int contentHeight() const { return juce::jmax (1, (int) rows.size()) * rowHeight; }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override; // a folder dragged out (onto the keys)

    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragMove (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void fileDragMove (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;

    static constexpr int rowHeight = 20;

private:
    enum class Kind { Pack, Folder, CollectionsHeader, Collection };
    struct Row
    {
        Kind kind = Kind::Pack;
        int pack = -1;          // index in the library's folders
        int collection = -1;
        juce::File dir;
        juce::String name;
        int count = 0, depth = 0;
        bool hasChildren = false, open = false, enabled = true;
    };
    void addFolderRows (int pack, const std::vector<FolderNode>&, int node);
    void dropFiles (const juce::StringArray& paths, int y);
    int rowAt (int y) const { return y / rowHeight; }

    SamplerEditor& editor;
    std::vector<Row> rows;
    std::set<juce::String> expanded; // full paths of open folders
    int dropRow = -1;
};

class CookOverlay : public juce::Component
{
public:
    explicit CookOverlay (SamplerEditor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void open();
    void reroll();
    void libraryChanged();

private:
    juce::Rectangle<int> panelArea() const;
    juce::Rectangle<int> cardArea (int i) const;
    juce::Rectangle<int> folderArea (int i) const;
    juce::Rectangle<int> slotArea (int i) const;

    SamplerEditor& editor;
    int recipe = 0;
    std::vector<bool> folderOn, collectionOn;
    juce::Rectangle<int> collectionArea (int i) const;
    std::set<juce::String> chosenCollectionFiles() const;
    std::array<juce::File, padsPerBank> picks;
    juce::ToggleButton splitOutToggle;
    juce::TextButton shuffle, cook, close, addFolder;
};

class SamplerEditor : public juce::AudioProcessorEditor,
                      public juce::DragAndDropContainer,
                      public juce::FileDragAndDropTarget,
                      private juce::Timer,
                      private juce::ListBoxModel
{
public:
    explicit SamplerEditor (SamplerProcessor&);
    ~SamplerEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

    SamplerProcessor& proc;

    int getSelectedPad() const noexcept { return selectedPad; }
    void selectPad (int pad);
    void playPad (int pad, bool down);
    void assignFiles (int firstPad, const juce::StringArray& paths);
    void shufflePad (int pad);
    // XAO KIT: the bank becomes a percussion kit (roles, levels, 808 and kick on one note).
    void shuffleKit();
    // CHIA OUT: routes the bank's 16 pads to Outputs 2..6 by fixed comboLayout() role.
    void splitOutputsByRole();
    // XAO PHIM: an instrument for the keys, only when the keys are empty.
    void shuffleKeys (bool announce);
    bool keysAreEmpty() const;
    void addPackFolder();
    // The keys' own sound (MIDI notes, letter keys): one file, or a folder / several files
    // spread over the keys by the notes in their names.
    void assignKeysPaths (const juce::StringArray&);
    int getKeyOctave() const noexcept { return keyOctave; }
    void setKeyOctave (int);                  // octave of the letter keys (A = C of it)
    // fromFiles: only these files (collections chosen in Nau nhanh), else the folders in folderMask.
    std::vector<PackLibrary::Entry> entriesFor (Tag, const std::vector<bool>* folderMask,
                                                const std::set<juce::String>* fromFiles = nullptr) const;
    const std::vector<PackLibrary::Entry>& allEntries() const { return entries; }
    const std::vector<PackLibrary::Entry>& libraryEntries() const { return libraryAll; } // packs switched off too

    // Library filters from the folder tree: one folder (empty = all) or one collection (-1 = none).
    const juce::File& getFolderFilter() const noexcept { return folderFilter; }
    int getCollectionFilter() const noexcept { return collectionFilter; }
    void setFolderFilter (const juce::File&);
    void setCollectionFilter (int);
    void newCollection (const juce::StringArray& files);   // asks for a name
    void renameCollection (int);
    int getBank() const noexcept { return bank; }
    void setBank (int);
    int getTab() const noexcept { return tab; }
    void setTab (int);

    // Library (left column and the THU VIEN tab share the filtered list).
    const std::vector<PackLibrary::Entry>& getFiltered() const { return filtered; }
    void auditionEntry (const PackLibrary::Entry&);   // at the song's tempo / key
    void hoverEntry (int row);                       // Nem: plays after a short hover (-1 = none)
    void toggleFavourite (const PackLibrary::Entry&);
    void setSort (int column, bool forwards);        // LibraryTable column ids, 0 = by name
    juce::var dragDescription (const juce::SparseSet<int>& rows) const;
    void holdPreview (bool held);                    // a held preview stops when the mouse goes up

    // Computer keyboard: pads (left hand), keys (right hand), functions (number row).
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;
    juce::String keyLabelForPad (int pad) const;     // the key that plays the pad (empty: keyboard off)
    int screenRowOfPad (int indexInBank) const;

private:
    // ListBoxModel (sample list)
    int getNumRows() override { return (int) filtered.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
    juce::var getDragSourceDescription (const juce::SparseSet<int>& rows) override;

    void timerCallback() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void packKit();
    void relinkMissing();
    void refilter();
    void refreshPanel();
    void layoutPanel();
    void setDevicePage (int);
    void saveKit();
    void loadKit();
    juce::Rectangle<int> panelArea() const;

    // Computer keyboard state.
    enum class KeyAction { Pad, Piano, OctaveDown, OctaveUp, Softer, Harder, Record, Loop, Keep, BankDown, BankUp, Toggle,
                           BarLoop, BarLoopShorter, BarLoopLonger, RepeatSlower, RepeatFaster, LoopStart };
    void setLoopBars (int pad, int loopBars);  // Lap o of a pad, with a toast
    void setLoopStart (int pad, int loopStart); // Lap o launch (at once / beat / bar), with a toast
    void setRepeatStep (int step);             // LAP step, with a toast
    int lastLoopBars = 3;                      // length LAP O takes when switched on by key (1 o)
    struct KeyBinding
    {
        int code = 0;          // for KeyPress::isKeyCurrentlyDown
        char ch = 0;           // the character on the key
        KeyAction action = KeyAction::Pad;
        int arg = 0;           // pad (row * 4 + col on screen) or semitone
        bool down = false;
        int playing = -1;      // pad or note started by this key (released with it)
    };
    std::vector<KeyBinding> bindings;
    int keyOctave = 4, velocityStep = 2;
    void buildBindings();
    void keyDown (KeyBinding&);
    void keyUp (KeyBinding&);
    void releaseAllKeys();
    bool typingInText() const;
    void keepIdea();
    void showToast (const juce::String&);
    void updateKeyButtons();
    juce::String toastText;
    double toastUntil = 0.0;
    bool previewHeld = false;

    ui::TTLookAndFeel lookAndFeel;
    juce::TooltipWindow tooltips { this, 600 };   // one-line tips (names, computer keys)
    ui::DefaultLookAndFeelScope lookAndFeelScope { lookAndFeel };
    ui::DeviceLookAndFeel knobLook;

    int selectedPad = 0, bank = 0, lastKitChange = -1, lastLibraryVersion = -1, tab = 0;
    int tagFilter = -1; // -1 all, numTags = loops
    bool lidOpen = false;
    int devicePage = 0; // 0 knobs, 1 stretch, 2 FX, 3 modulation, 4 layers

    // Top bar
    juce::TextButton cookButton, stopAllButton, kitMenuButton;
    juce::OwnedArray<DropButton> tabs;

    // Library
    juce::TextEditor search;
    juce::OwnedArray<juce::TextButton> tagChips;
    juce::TextButton addFolderButton, tasteButton, missingButton;
    int hoverRow = -1, tastedRow = -1, sortColumn = 0, shownMissing = -1;
    bool sortForwards = true;
    double hoverSince = 0.0;
    FolderTree folderTree { *this };
    juce::Viewport folderView;
    juce::ListBox sampleList;
    std::vector<PackLibrary::Entry> libraryAll, entries, filtered; // all / packs on, not hidden / shown
    juce::File folderFilter;
    int collectionFilter = -1;
    void libraryMenu (int row);

    // Sample + pad device
    WaveView wave { *this };
    juce::TextButton shuffleButton, lidButton, lockButton, gateQuickButton, filterModeBtn;
    juce::OwnedArray<juce::TextButton> pageButtons;
    juce::OwnedArray<PadKnob> closedKnobs, openKnobs;
    juce::ComboBox modeBox, chokeBox, outBox, loopBarsBox, loopStartBox;
    juce::Label modeLabel, chokeLabel, outLabel, loopBarsLabel;
    juce::ToggleButton monoToggle;

    // Pads
    juce::OwnedArray<juce::TextButton> bankButtons;
    juce::TextButton shuffleKitButton, shuffleKeysButton, splitOutButton;
    juce::TextButton keysButton, loopButton, layoutButton;
    juce::ComboBox repeatBox, swingBox;
    class MidiDragButton : public juce::TextButton
    {
    public:
        std::function<juce::File()> onMakeFile;
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (dragged || e.getDistanceFromDragStart() < 6 || ! onMakeFile)
                return;
            dragged = true;
            const auto f = onMakeFile();
            if (f.existsAsFile())
                juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this);
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            dragged = false;
            juce::TextButton::mouseUp (e);
        }
    private:
        bool dragged = false;
    };
    MidiDragButton midiDragButton;
    KeysSoundBox keysSound { *this };
    juce::OwnedArray<PadButton> pads;
    juce::Slider outKnob;
    juce::Label outKnobLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> outAttachment;

    ChopView chopView { *this };
    DrawView drawView { *this };
    LibraryTable libraryTable { *this };
    GuideView guideView { *this };
    ResampleBar resampleBar { *this };
    KeysView keysView { *this };
    StretchView stretchView { *this };
    FxView fxView { *this };
    ModView modView { *this };
    LayerView layerView { *this };
    MacroStrip macroStrip { proc };
    SongBar songBar { *this };
    CookOverlay cookOverlay { *this };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Random random;

    friend class PadButton;
    friend class WaveView;
    friend class CookOverlay;
    friend class FolderTree;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SamplerEditor)
};
} // namespace ttmix::sampler
