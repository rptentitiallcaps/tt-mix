#pragma once

// Tabs CHOP and PHIM of Bep Anh Trung 2 (the middle column; library and pads stay).
//  CHOP: a loop cut into slices (transient, grid, equal, by hand), poured into a bank of 16
//        pads, and a MIDI file to drag into the DAW that replays the loop.
//  PHIM: one pad's sample across the keyboard: root note, poly/mono/slide, glide, bend range,
//        scale lock. Notes outside the scale are dimmed on the keyboard.

#include "SamplerProcessor.h"
#include "dsp/Guide.h"
#include "ui/DeviceStyle.h"

#include <juce_audio_utils/juce_audio_utils.h>

namespace ttmix::sampler
{
class SamplerEditor;

class ChopView : public juce::Component,
                 public juce::DragAndDropTarget,
                 public juce::FileDragAndDropTarget,
                 public juce::SettableTooltipClient
{
public:
    explicit ChopView (SamplerEditor&);
    ~ChopView() override;

    void load (const juce::File&);   // reads the file in the background, cuts, pours into a free bank
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

    void pourIntoBank (int bank);
    void sendToDraw (int bank);         // 1-click CHOP -> VE: pour bank + populate slice pattern + open VE
    juce::File writeMidiFile() const;   // temporary .mid of the slices (bank notes, loop tempo)

private:
    enum Mode { Smart = 0, Transient, Grid, Equal, Manual };

    struct Loaded
    {
        juce::File file;
        std::vector<float> mono;
        double sampleRate = 44100.0;
        double bpm = 0.0; // detected, 0 = unknown
        int keyTonic = -1;
        bool keyMinor = true;
    };

    void loaded (std::unique_ptr<Loaded>);
    void recut();
    void classifySlices();
    void setMode (int);
    juce::Rectangle<float> plotArea() const;
    juce::Rectangle<float> faceArea() const;
    float xOf (int64_t frame) const;
    int64_t frameAt (float x) const;
    int markerNear (float x) const;   // index into slices, -1 = none (slice 0 never moves)
    int sliceAt (float x) const;
    void audition (int slice);
    double bpm() const { return bpmKnob.getValue(); }

    class MidiDragBox : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit MidiDragBox (ChopView& o) : owner (o) {}
        void paint (juce::Graphics&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override { dragging = false; }

    private:
        ChopView& owner;
        bool dragging = false;
    };

    SamplerEditor& editor;
    std::unique_ptr<Loaded> source;
    std::vector<float> peaks;          // min/max pairs for drawing
    std::vector<int64_t> slices, undoSlices;
    std::vector<Tag> sliceTags;
    std::vector<int> sliceRoles;       // 0=melodic, 1=kick, 2=snare/clap, 3=hat/perc
    int mode = Smart, dragMarker = -1, playingSlice = -1;
    uint32_t smartSeed = 0;
    double viewStart = 0.0, viewSpan = 1.0; // horizontal zoom [1x..16x]
    bool loading = false, autoPour = false;
    juce::String status;

    juce::OwnedArray<juce::TextButton> modeButtons;
    juce::Slider sensKnob, countKnob, bpmKnob;
    juce::Label sensLabel, gridLabel, countLabel, bpmLabel, bankLabel;
    juce::ComboBox gridBox, bankBox, flipBox;
    juce::ToggleButton chokeToggle, gateToggle, syncToggle;
    juce::TextButton pourButton, toDrawButton, openButton, findButton, undoButton, halfBpmBtn, dblBpmBtn;
    MidiDragBox midiBox { *this };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ThreadPool pool { 1 };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    ui::DeviceLookAndFeel knobLook;

    JUCE_DECLARE_NON_COPYABLE (ChopView)
};

// Keyboard that dims the notes outside the scale and marks the root note.
class ScaleKeyboard : public juce::MidiKeyboardComponent,
                      public juce::TooltipClient
{
public:
    ScaleKeyboard (juce::MidiKeyboardState&, const KitModel&);
    juce::String getTooltip() override;   // the letter key that plays the note under the mouse
    std::function<int()> lettersFrom; // first note the letter keys play (-1: none)

protected:
    void drawWhiteNote (int note, juce::Graphics&, juce::Rectangle<float>, bool isDown, bool isOver,
                        juce::Colour lineColour, juce::Colour textColour) override;
    void drawBlackNote (int note, juce::Graphics&, juce::Rectangle<float>, bool isDown, bool isOver,
                        juce::Colour fillColour) override;
    juce::String getWhiteNoteText (int note) override;

private:
    const KitModel& kit;
};

// Octave knob beside the keyboard: a stepped rotary knob with one detent per octave (the note
// the A key plays), the octaves printed round it, the current one large below. Drag or scroll
// the knob, click a printed octave to jump, the chevrons step; Z / X do the same from the keys.
class OctaveSelector : public juce::Component,
                       public juce::SettableTooltipClient
{
public:
    OctaveSelector();
    ~OctaveSelector() override;

    std::function<int()> getOctave;
    std::function<void (int)> setOctave;
    void setRange (int lowestOctave, int highestOctave);
    void setTip (const juce::String&);
    void update();   // the octave changed elsewhere (Z / X, state)

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    enum Part { none = -100, down = -1, up = -2 };   // >= 0: a printed octave
    int partAt (juce::Point<float>) const;
    juce::Point<float> labelCentre (int index) const;
    juce::Rectangle<float> downArea() const, upArea() const;
    void step (int delta);

    ui::DeviceLookAndFeel knobLook;
    juce::Slider knob;
    juce::Rectangle<float> knobArea, valueArea;
    int lowest = 1, highest = 7;
    int hover = none, pressed = none;
};

class KeysView : public juce::Component,
                 public juce::DragAndDropTarget,
                 public juce::FileDragAndDropTarget,
                 private juce::MidiKeyboardState::Listener
{
public:
    explicit KeysView (SamplerEditor&);
    ~KeysView() override;
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void refresh();              // after a kit change (source pad, settings)
    void usePad (int pad);       // the pad clicked while this tab is open becomes the source
    // Keys played from the computer keyboard (shown on the on-screen keyboard too).
    void pressNote (int note, float velocity);
    void releaseNote (int note);
    void octaveChanged();        // the letter keys moved: label, and the keyboard shows them

    // A sound dropped here becomes the keys' own sound (the pads keep theirs).
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override { setHover (true); }
    void itemDragExit (const SourceDetails&) override { setHover (false); }
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { setHover (true); }
    void fileDragExit (const juce::StringArray&) override { setHover (false); }

private:
    void edit (const std::function<void (KeysSettings&)>&);
    juce::Rectangle<float> faceArea() const;
    void handleNoteOn (juce::MidiKeyboardState*, int, int note, float velocity) override;
    void handleNoteOff (juce::MidiKeyboardState*, int, int note, float) override;
    void usePaths (const juce::StringArray&); // a sound, several, or a folder
    void setHover (bool);
    int soundSlot() const;       // the keys' own sound, or the source pad

    SamplerEditor& editor;
    juce::MidiKeyboardState keyState; // the on-screen keyboard: plays the keys only
    bool hover = false;
    juce::TextButton playToggle, multiToggle, splitToggle, folkPresetBtn, loadSfzBtn, clearSound;
    std::unique_ptr<juce::FileChooser> sfzChooser;
    juce::OwnedArray<juce::TextButton> modeButtons;
    juce::Slider rootKnob, glideKnob, bendKnob;
    juce::Label rootLabel, glideLabel, bendLabel, scaleLabel, keyLabel, modeLabel, outLabel;
    juce::ComboBox scaleBox, keyBox, outBox;
    juce::TextButton detectButton, followSong, relKeyBtn;
    // Smart Diatonic Chord I-VII bar (Nhac Ly Co Ban 1 & 2)
    juce::TextButton chordTypeBtn, chordInvBtn;
    std::array<juce::TextButton, 7> chordBtns;
    int chordType = 3; // 3 = Triad, 7 = 7th, 9 = 9th
    int chordInv = 0;  // 0 = Root, 1 = 1st inv, 2 = 2nd inv
    int activeChordIdx = -1;
    std::array<int, 5> activeChordNotes {};
    int activeChordCount = 0;
    void updateSmartChords();
    void triggerSmartChord (int degIndex);
    void releaseSmartChord();
    OctaveSelector octave;
    ScaleKeyboard keyboard;
    ui::DeviceLookAndFeel knobLook;
    bool updating = false;

    JUCE_DECLARE_NON_COPYABLE (KeysView)
};
// Co gian page of the pad device: how the selected pad follows the song tempo and key.
class StretchView : public juce::Component
{
public:
    explicit StretchView (SamplerEditor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();              // after a kit change or a new selected pad
    void setInk (juce::Colour);

private:
    void edit (const std::function<void (PadSettings&)>&);

    SamplerEditor& editor;
    juce::OwnedArray<juce::TextButton> modeButtons;
    juce::TextButton syncToggle, keyToggle, reverseToggle, freezeToggle;
    juce::Slider bpmKnob, sizeKnob, densityKnob, spreadKnob;
    juce::Label modeLabel, bpmLabel, sizeLabel, densityLabel, spreadLabel;
    juce::Colour ink { 0xffd8e2ea };
    ui::DeviceLookAndFeel knobLook;
    bool updating = false;

    JUCE_DECLARE_NON_COPYABLE (StretchView)
};

// Song tempo (when the DAW gives none) and song key, in the top bar.
class SongBar : public juce::Component
{
public:
    explicit SongBar (SamplerEditor&);
    void resized() override;
    void refresh();              // kit change
    void poll();                 // timer: follows the DAW tempo

private:
    SamplerEditor& editor;
    juce::Slider tempo;
    juce::ComboBox keyBox;
    juce::TextButton relKeyBtn;
    double shownHost = -1.0;
    bool updating = false;

    JUCE_DECLARE_NON_COPYABLE (SongBar)
};
// FX page of the pad device: up to 4 modules on the selected pad, the 2 send buses (A reverb,
// B delay) and the pad's send levels. The selected module's controls are built from its specs.
class FxView : public juce::Component
{
public:
    explicit FxView (SamplerEditor&);
    void resized() override;
    void paint (juce::Graphics&) override;
    void refresh();
    void setInk (juce::Colour);

private:
    struct Control
    {
        int index = 0;
        std::unique_ptr<juce::Slider> knob;
        std::unique_ptr<juce::ComboBox> box;
        std::unique_ptr<juce::TextButton> toggle;
        juce::Label caption;
    };

    std::array<FxSlotSettings, fxSlotsPerPad> current() const;
    void store (const std::array<FxSlotSettings, fxSlotsPerPad>&);
    void chooseModule (int slot);
    void slotMenu (int slot);
    void rebuild();
    void layoutControls();
    void setValue (int index, float v);

    SamplerEditor& editor;
    ui::DeviceLookAndFeel knobLook;
    int target = 0; // 0 = the pad, 1 = bus A, 2 = bus B
    int slot = 0, page = 0;
    juce::String builtFor;
    juce::OwnedArray<juce::TextButton> targetButtons, slotButtons;
    juce::TextButton onToggle, removeButton, prevPage, nextPage;
    juce::Slider sendA, sendB;
    juce::Label sendALabel, sendBLabel, emptyLabel;
    std::vector<std::unique_ptr<Control>> controls;
    juce::Colour ink { 0xffd8e2ea };
    bool updating = false;

    JUCE_DECLARE_NON_COPYABLE (FxView)
};

// DIEU CHE page: 2 LFOs, 2 aux envelopes and 4 routes (source -> target, amount).
class ModView : public juce::Component
{
public:
    explicit ModView (SamplerEditor&);
    void resized() override;
    void paint (juce::Graphics&) override;
    void refresh();
    void setInk (juce::Colour);

private:
    void edit (const std::function<void (PadSettings&)>&);

    struct LfoRow
    {
        juce::ComboBox shape, division;
        juce::Slider rate;
        juce::TextButton sync, retrig;
    };
    struct EnvRow
    {
        juce::Slider attack, decay;
    };
    struct RouteRow
    {
        juce::ComboBox source, target;
        juce::Slider amount;
    };

    SamplerEditor& editor;
    std::array<LfoRow, 2> lfo;
    std::array<EnvRow, 2> env;
    std::array<RouteRow, modRoutesPerPad> route;
    juce::Colour ink { 0xffd8e2ea };
    bool updating = false;

    JUCE_DECLARE_NON_COPYABLE (ModView)
};

// LOP page: the pad's sample and 3 more layers, each with a velocity range. Layers that fit a
// hit take turns (round robin).
class LayerView : public juce::Component,
                  public juce::DragAndDropTarget,
                  public juce::FileDragAndDropTarget
{
public:
    explicit LayerView (SamplerEditor&);
    void resized() override;
    void paint (juce::Graphics&) override;
    void refresh();
    void setInk (juce::Colour);

    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    juce::Rectangle<int> rowArea (int layer) const;
    int rowAt (int y) const;
    void assign (int layer, const juce::File&);
    void editRange (int layer);

    SamplerEditor& editor;
    std::array<juce::Slider, maxLayers> range;
    std::array<juce::TextButton, maxLayers> openButtons, clearButtons;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Colour ink { 0xffd8e2ea };
    bool updating = false;

    JUCE_DECLARE_NON_COPYABLE (LayerView)
};

// The 4 macros under the pads. Right click: MIDI learn.
class MacroStrip : public juce::Component, private juce::Timer
{
public:
    explicit MacroStrip (SamplerProcessor&);
    ~MacroStrip() override;
    void resized() override;

private:
    class Knob : public juce::Slider
    {
    public:
        std::function<void()> onMenu;
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu() && onMenu != nullptr)
                onMenu();
            else
                juce::Slider::mouseDown (e);
        }
    };

    void timerCallback() override;
    void updateCaptions();

    SamplerProcessor& proc;
    ui::DeviceLookAndFeel knobLook;
    std::array<Knob, numMacros> knobs;
    std::array<juce::Label, numMacros> captions;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, numMacros> attachments;
    int shownLearn = -2;
    std::array<int, numMacros> shownCC { -2, -2, -2, -2 };

    JUCE_DECLARE_NON_COPYABLE (MacroStrip)
};
// THU VIEN tab: the filtered library as a table (tempo, key, note, length, folder), sortable.
class LibraryTable : public juce::Component, private juce::TableListBoxModel
{
public:
    enum Column { Star = 1, Name, Kind, Bpm, Key, Note, Length, Folder };

    explicit LibraryTable (SamplerEditor&);
    void resized() override;
    void paint (juce::Graphics&) override;
    void update();               // the filtered list changed
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    int getNumRows() override;
    void paintRowBackground (juce::Graphics&, int row, int width, int height, bool selected) override;
    void paintCell (juce::Graphics&, int row, int column, int width, int height, bool selected) override;
    void cellClicked (int row, int column, const juce::MouseEvent&) override;
    void cellDoubleClicked (int row, int column, const juce::MouseEvent&) override;
    void sortOrderChanged (int column, bool forwards) override;
    juce::var getDragSourceDescription (const juce::SparseSet<int>& rows) override;

    SamplerEditor& editor;
    juce::TableListBox table;
    bool held = false;

    JUCE_DECLARE_NON_COPYABLE (LibraryTable)
};
// DAN DUONG tab: problems of the bank's pads, each with a one-click fix.
class GuideView : public juce::Component
{
public:
    explicit GuideView (SamplerEditor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();              // after a kit change, a new bank or the song key

private:
    void apply (const GuideIssue&);
    juce::Rectangle<int> rowArea (int i) const;

    SamplerEditor& editor;
    std::vector<GuideIssue> issues;
    juce::OwnedArray<juce::TextButton> fixButtons;
    juce::TextButton fixAll;
    int bank = 0;

    JUCE_DECLARE_NON_COPYABLE (GuideView)
};

// Under the pads: record a pad or the kit into a new sample, and keep the last minute as MIDI.
class ResampleBar : public juce::Component
{
public:
    explicit ResampleBar (SamplerEditor&);
    void resized() override;
    void poll();                 // timer: recording time, a finished recording, notes kept
    void toggle (int source);    // starts recording a pad (or -1, the kit), or stops the recording

private:
    class KeepBox : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit KeepBox (SamplerProcessor& p) : proc (p) {}
        void paint (juce::Graphics&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override { dragging = false; }
        int shown = -1;

    private:
        SamplerProcessor& proc;
        bool dragging = false;
    };


    SamplerEditor& editor;
    juce::TextButton padRec, kitRec;
    KeepBox keepBox;
    int recording = -2;          // source being recorded (-2 none)
    int recordedPad = 0;
    double stopAsked = 0.0;      // ms, when the user asked to stop (0 = not asked)

    JUCE_DECLARE_NON_COPYABLE (ResampleBar)
};

// Tab VE: 16/32-step pad sequencer with DAW sync, live record, row lock, density/variation,
// tempo controls, and MIDI drag-out (all or by role) that auto-stops playback.
class DrawView : public juce::Component,
                 public juce::DragAndDropTarget
{
public:
    explicit DrawView (SamplerEditor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();
    void poll();

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;

private:
    class PatternDragBox : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        PatternDragBox (DrawView& o, const juce::String& label, bool byRole, bool asWav = false)
            : owner (o), caption (label), roleOnly (byRole), wavMode (asWav) {}
        void paint (juce::Graphics&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override { dragging = false; }

    private:
        DrawView& owner;
        juce::String caption;
        bool roleOnly = false, wavMode = false, dragging = false;
    };

    juce::Rectangle<int> gridArea() const;
    juce::Rectangle<int> keyLaneArea() const;
    juce::Rectangle<int> chordStripArea() const;
    juce::Rectangle<int> miniKeyArea() const;
    int hitTestMiniKey (juce::Point<int> pt) const;
    int rowHeight() const;
    int headerWidth() const { return 166; }
    bool hitTestGrid (juce::Point<int> pt, int& row, int& step) const;
    bool hitTestKeyLane (juce::Point<int> pt, int& laneRow, int& step) const;
    void setCell (int row, int step, uint8_t vel);
    void toggleKeyCell (int laneRow, int step, bool removeOnly);
    void changeTempo (double bpm);
    void updateDrawChords();
    void triggerDrawChord (int degIndex);
    void releaseDrawChord();

    SamplerEditor& editor;
    juce::TextButton playBtn, recBtn, stepsBtn, suggestBtn, varyBtn, addRowBtn, clearBtn, keepToGridBtn, slideBtn;
    juce::TextButton bpmDownBtn, bpmUpBtn, bpmHalfBtn, bpmDblBtn, tapBtn;
    juce::TextButton chordTypeBtn, chordInvBtn;
    std::array<juce::TextButton, 7> chordBtns;
    juce::OwnedArray<juce::TextButton> slotButtons;
    juce::ComboBox swingBox, keyInstBox;
    juce::Slider densitySlider;
    juce::Label densityLabel, bpmReadout, keyLaneLabel;
    PatternDragBox dragAllBox { *this, juce::String::fromUTF8 ("K\xc3\x89O MIDI"), false, false };
    PatternDragBox dragRoleBox { *this, "THEO VAI", true, false };
    PatternDragBox dragWavBox { *this, juce::String::fromUTF8 ("K\xc3\x89O WAV"), false, true };

    int suggestIdx = 0;
    uint32_t varySeed = 1;
    int lastStep = -1, lastPlayingSlot = -1, lastPendingSlot = -1;
    int heldMiniNote = -1;
    int chordType = 3, chordInv = 0, activeChordIdx = -1, activeChordCount = 0;
    std::array<int, 5> activeChordNotes {};
    bool painting = false;
    uint8_t paintVal = 104;
    double lastTapMs = 0.0;

    JUCE_DECLARE_NON_COPYABLE (DrawView)
};
} // namespace ttmix::sampler
