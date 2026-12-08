#pragma once

#include "ModulePanels.h"

namespace ttmix::ui
{
// Reference Match: load a reference song, see its tonal balance against this track.
class RefMatchPanel : public GenericPanel, private juce::Thread
{
public:
    RefMatchPanel (TTMixProcessor& p, int moduleIndex);
    ~RefMatchPanel() override;

    void refresh() override;
    void paint (juce::Graphics&) override;

protected:
    int extraHeight() const override { return 190; }
    void layoutExtra (juce::Rectangle<int>) override;

private:
    void run() override;
    void chooseFile();
    void updateNameLabel();

    juce::TextButton loadButton, clearButton;
    juce::Label nameLabel;
    juce::Rectangle<int> graphArea;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::File pendingFile;
    std::array<float, 10> reference {}, input {}, correction {};
    bool hasReference = false;
};

// Every TT Mix in the session: Virtual Auto-Bus VCA strip + colour-coded tracks + loudness.
class MixOverview : public juce::Component
{
public:
    explicit MixOverview (TTMixProcessor& p);
    void refresh();
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    struct Row
    {
        int slot = -1;
        juce::String name;
        int role = 0, instrument = 0;
        int busGroup = 0;
        uint32_t colourArgb = 0xfff59e28u;
        float shortTerm = -100.0f, integrated = -100.0f, peak = -100.0f;
        std::array<float, 6> bands {};
        bool self = false, idle = false;
        juce::Rectangle<float> busBadgeRect;
    };

    struct BusStripUi
    {
        juce::Slider trim;
        juce::TextButton mute { "M" };
        juce::TextButton solo { "S" };
        juce::Rectangle<float> cardRect;
        int trackCount = 0;
    };

    TTMixProcessor& processor;
    std::vector<Row> rows;
    std::array<unsigned, 64> lastBeat {};
    std::array<int, 64> idleTicks {};
    std::array<BusStripUi, InstanceHub::numBuses> busUi;
    juce::TextButton autoBusBtn;
    juce::TextButton resetPeaks;
};
} // namespace ttmix::ui
