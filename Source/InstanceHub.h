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
  static constexpr float bandCentres[numBands] = {250.0f,  500.0f,  1000.0f,
                                                  2000.0f, 4000.0f, 8000.0f};

    struct Slot
    {
        std::atomic<bool> used { false };
        std::atomic<int> role { 0 };
        std::atomic<int> instrument { 0 };
        std::atomic<float> shortTerm { -100.0f }, integrated { -100.0f }, peakDb { -100.0f };
        std::array<std::atomic<float>, numBands> bands {};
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

  void setName(const Slot *slot, const juce::String &name);
  juce::String getName(int index) const;

private:
  InstanceHub() = default;

  std::array<Slot, maxSlots> slots;
  std::array<juce::String, maxSlots> names;
  mutable juce::CriticalSection lock;
  int nextSerial = 1;
};
} // namespace ttmix
