#include "InstanceHub.h"
#include "dsp/TrackClassifier.h"

#include <cmath>

namespace ttmix
{
InstanceHub& InstanceHub::get()
{
    static InstanceHub hub;
    return hub;
}

InstanceHub::Slot* InstanceHub::acquire()
{
    const juce::ScopedLock sl (lock);
    for (size_t i = 0; i < slots.size(); ++i)
    {
        auto& s = slots[i];
        if (! s.used.load())
        {
            s.role = 0;
            s.instrument = 0;
            s.busGroup = 0;
            s.colourArgb = dsp::busGroupColourArgb (dsp::BusGroup::Vocal);
            s.hasDawColour = false;
            s.dawColourArgb = 0u;
            s.shortTerm = -100.0f;
            s.integrated = -100.0f;
            s.peakDb = -100.0f;
            for (auto& b : s.bands)
                b.store (-100.0f);
            s.serial = nextSerial++;
            names[i] = juce::String::fromUTF8 ("K\xc3\xaanh ") + juce::String (s.serial.load());
            s.used = true;
            return &s;
        }
    }
    return nullptr;
}

void InstanceHub::release (Slot* slot)
{
    if (slot == nullptr)
        return;
    const juce::ScopedLock sl (lock);
    slot->used = false;

    bool anyLeft = false;
    for (const auto& s : slots)
        if (s.used.load (std::memory_order_relaxed))
            anyLeft = true;

    if (! anyLeft)
    {
        for (auto& b : buses)
        {
            b.trimDb.store (0.0f, std::memory_order_relaxed);
            b.mute.store (false, std::memory_order_relaxed);
            b.solo.store (false, std::memory_order_relaxed);
        }
    }
}

bool InstanceHub::anyBusSolo() const noexcept
{
    for (const auto& b : buses)
        if (b.solo.load (std::memory_order_relaxed))
            return true;
    return false;
}

float InstanceHub::effectiveBusGainLinear (int busGroup) const noexcept
{
    if (busGroup < 0 || busGroup >= numBuses)
        return 1.0f;
    const auto& b = buses[(size_t) busGroup];
    if (b.mute.load (std::memory_order_relaxed))
        return 0.0f;
    if (anyBusSolo() && ! b.solo.load (std::memory_order_relaxed))
        return 0.0f;
    const float db = juce::jlimit (-18.0f, 12.0f, b.trimDb.load (std::memory_order_relaxed));
    return std::abs (db) < 0.01f ? 1.0f : std::pow (10.0f, db * 0.05f);
}

void InstanceHub::autoGroupAllSlots()
{
    const juce::ScopedLock sl (lock);
    for (size_t i = 0; i < slots.size(); ++i)
    {
        auto& s = slots[i];
        if (! s.used.load (std::memory_order_relaxed))
            continue;
        const auto cls = dsp::classifyTrackName (names[i].toStdString());
        if (cls.matched)
        {
            s.busGroup.store ((int) cls.bus, std::memory_order_relaxed);
            s.colourArgb.store (cls.colourArgb, std::memory_order_relaxed);
        }
        else
        {
            const auto defBus = dsp::defaultBusForRole (s.role.load(), s.instrument.load());
            s.busGroup.store ((int) defBus, std::memory_order_relaxed);
            s.colourArgb.store (dsp::colourForRoleAndBus (s.role.load(), s.instrument.load(), defBus), std::memory_order_relaxed);
        }
    }
}

int InstanceHub::indexOf (const Slot* slot) const noexcept
{
    for (size_t i = 0; i < slots.size(); ++i)
        if (&slots[i] == slot)
            return (int) i;
    return -1;
}

void InstanceHub::setName (const Slot* slot, const juce::String& name)
{
    const int i = indexOf (slot);
    if (i < 0)
        return;
    const juce::ScopedLock sl (lock);
    names[(size_t) i] = name;
}

juce::String InstanceHub::getName (int index) const
{
    const juce::ScopedLock sl (lock);
    return juce::isPositiveAndBelow (index, maxSlots) ? names[(size_t) index] : juce::String();
}
} // namespace ttmix
