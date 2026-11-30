#include "InstanceHub.h"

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
