#pragma once

#include <juce_core/juce_core.h>

#include <array>
#include <atomic>

namespace ttmix {
// Shared by every TT Mix instance loaded in the same host process. Lets a beat
// track hear which frequencies the vocal track uses (Unmask) and feeds the Mix
// Overview page. Audio threads only touch the atomics; names are guarded by a
// lock and used on the message thread.
class InstanceHub {
public:
  static constexpr int maxSlots = 64;
  static constexpr int numBands = 6;
  static constexpr int numZoneBands = 8;
  static constexpr int numBuses = 5; // 0=VOCAL, 1=DRUMS, 2=BASS, 3=MUSIC, 4=FX
  static constexpr float bandCentres[numBands] = {250.0f,  500.0f,  1000.0f,
                                                  2000.0f, 4000.0f, 8000.0f};
  // 8 psychoacoustic zone centres matching MixRules::zones():
  // Tram, Am, Duc, Hop (500-1k), Ro loi, Choi, Xi, Sang.
  static constexpr float zoneCentres[numZoneBands] = {65.0f,   180.0f,  360.0f,  720.0f,
                                                      1600.0f, 3500.0f, 6800.0f, 12000.0f};

    struct BusState
    {
        std::atomic<float> trimDb { 0.0f };
        std::atomic<bool> mute { false };
        std::atomic<bool> solo { false };
    };

    struct Slot
    {
        std::atomic<bool> used { false };
        std::atomic<int> role { 0 };
        std::atomic<int> instrument { 0 };
        std::atomic<int> busGroup { 0 }; // 0..4 = Virtual Bus, 5 = None (independent)
        std::atomic<uint32_t> colourArgb { 0xfff59e28u };
        std::atomic<bool> hasDawColour { false };
        std::atomic<uint32_t> dawColourArgb { 0u };
        std::atomic<float> shortTerm { -100.0f }, integrated { -100.0f }, peakDb { -100.0f };
        std::array<std::atomic<float>, numBands> bands {};
        std::array<std::atomic<float>, numZoneBands> zoneBands {};
        std::atomic<unsigned> heartbeat { 0 };
        std::atomic<int> serial { 0 };
        std::atomic<bool> spaceOn { false };
        std::atomic<float> spaceX { 0.0f }, spaceY { 0.22f }, spaceZ { 0.0f };
    };

  static InstanceHub &get();

  Slot *acquire();
  void release(Slot *slot);
  int indexOf(const Slot *slot) const noexcept;
  Slot &at(int index) noexcept { return slots[(size_t)index]; }

  BusState &bus(int index) noexcept { return buses[(size_t) juce::jlimit (0, numBuses - 1, index)]; }
  const BusState &bus(int index) const noexcept { return buses[(size_t) juce::jlimit (0, numBuses - 1, index)]; }
  bool anyBusSolo() const noexcept;
  float effectiveBusGainLinear(int busGroup) const noexcept;
  void autoGroupAllSlots();

  void setName(const Slot *slot, const juce::String &name);
  juce::String getName(int index) const;

private:
  InstanceHub() = default;

  std::array<Slot, maxSlots> slots;
  std::array<BusState, numBuses> buses;
  std::array<juce::String, maxSlots> names;
  mutable juce::CriticalSection lock;
  int nextSerial = 1;
};
} // namespace ttmix
