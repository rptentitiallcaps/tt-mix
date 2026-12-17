#pragma once

// Lock-free cross-process MCP Live Bridge shared between:
//   - BepAnhTrungMCP (MCP server process)
//   - Bep Anh Trung (TTMix VST3 / AU / Standalone)
//   - Bep Anh Trung 2 (Sampler VST3 / AU / Standalone)
// Zero heap allocations after init; safe on audio & message threads.

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>

#if defined(_WIN32)
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
#elif defined(__APPLE__) || defined(__linux__)
  #include <fcntl.h>
  #include <sys/mman.h>
  #include <sys/stat.h>
  #include <unistd.h>
#endif

namespace ttmix::mcp
{
static constexpr uint32_t kBridgeMagic = 0x4241544Du; // "BATM"
static constexpr int kMaxInstances = 16;
static constexpr int kCmdRingSize = 32;
static constexpr int kMaxPatternNotes = 256;

enum class InstanceKind : int32_t
{
    Empty = 0,
    BepAnhTrung1 = 1,
    BepAnhTrung2 = 2
};

enum class CmdKind : int32_t
{
    None = 0,
    SetParam = 1,        // textA = paramId, f0 = value
    LoadPreset = 2,      // textA = presetName
    SetSpatial3D = 3,    // f0 = on(0/1), f1 = x, f2 = y, f3 = z, f4 = orbit
    SetBusVca = 4,       // i0 = busGroup (0..5), f0 = trimDb (-12..+6)
    PlayNotes = 5,       // i0 = count (0..8), notes[0..7], i1 = holdMs
    TriggerPad = 6       // i0 = padIndex (0..15), f0 = velocity (0..1)
};

struct InstanceSlot
{
    std::atomic<int32_t> kind { 0 };         // InstanceKind
    std::atomic<uint64_t> heartbeatMs { 0 }; // steady epoch ms
    std::atomic<int32_t> role { 0 };
    std::atomic<int32_t> busGroup { 0 };
    std::atomic<float> lufs { -100.0f };
    std::atomic<float> peakDb { -100.0f };
    std::atomic<int32_t> spaceOn { 0 };
    std::atomic<float> spaceX { 0.0f };
    std::atomic<float> spaceY { 0.22f };
    std::atomic<float> spaceZ { 0.0f };
    std::atomic<float> bpm { 120.0f };
    std::atomic<int32_t> playing { 0 };
    char trackName[48] {};
};

struct McpCommand
{
    std::atomic<uint32_t> seq { 0 };
    int32_t targetSlot = -1; // -1 = all matching kind, >= 0 = specific slot
    int32_t targetKind = 0;  // 0 = any, 1 = BAT1, 2 = BAT2
    int32_t cmd = 0;         // CmdKind
    int32_t i0 = 0;
    int32_t i1 = 0;
    float f0 = 0.0f;
    float f1 = 0.0f;
    float f2 = 0.0f;
    float f3 = 0.0f;
    float f4 = 0.0f;
    uint8_t notes[8] {};
    char textA[64] {};
};

struct PatternNote
{
    uint8_t pitch = 60;
    uint8_t velocity = 100;
    uint16_t channel = 1;
    int32_t startBeatX1000 = 0; // beat * 1000 (e.g. 1500 = beat 1.5)
    int32_t durBeatX1000 = 500;
};

struct LivePattern
{
    std::atomic<uint32_t> seq { 0 };
    std::atomic<int32_t> active { 0 };
    std::atomic<int32_t> targetSlot { -1 }; // -1 = all BAT2 instances
    std::atomic<int32_t> lengthBeatsX1000 { 16000 }; // default 4 bars (16 beats)
    std::atomic<int32_t> bpmX100 { 12000 };
    std::atomic<int32_t> noteCount { 0 };
    char name[48] {};
    PatternNote notes[kMaxPatternNotes] {};
};

struct SharedBridgeState
{
    std::atomic<uint32_t> magic { 0 };
    std::atomic<uint32_t> cmdSeq { 0 };
    InstanceSlot instances[kMaxInstances] {};
    McpCommand cmds[kCmdRingSize] {};
    LivePattern pattern {};
};

class McpBridge
{
public:
    static McpBridge& get() noexcept
    {
        static McpBridge inst;
        return inst;
    }

    static uint64_t nowMs() noexcept
    {
        return (uint64_t) std::chrono::duration_cast<std::chrono::milliseconds> (
                   std::chrono::system_clock::now().time_since_epoch())
            .count();
    }

    int registerInstance (InstanceKind kind, const char* name) noexcept
    {
        if (state == nullptr)
            return -1;
        const uint64_t now = nowMs();
        for (int i = 0; i < kMaxInstances; ++i)
        {
            auto& s = state->instances[i];
            int32_t expected = (int32_t) InstanceKind::Empty;
            const bool stale = s.kind.load (std::memory_order_relaxed) != 0
                            && (now > s.heartbeatMs.load (std::memory_order_relaxed) + 15000ULL);
            if (stale)
                s.kind.store (0, std::memory_order_relaxed);
            if (s.kind.compare_exchange_strong (expected, (int32_t) kind, std::memory_order_acq_rel))
            {
                s.heartbeatMs.store (now, std::memory_order_release);
                setName (i, name);
                return i;
            }
        }
        return -1;
    }

    void unregisterInstance (int slot) noexcept
    {
        if (state == nullptr || slot < 0 || slot >= kMaxInstances)
            return;
        state->instances[slot].kind.store ((int32_t) InstanceKind::Empty, std::memory_order_release);
        state->instances[slot].heartbeatMs.store (0, std::memory_order_relaxed);
    }

    void setName (int slot, const char* name) noexcept
    {
        if (state == nullptr || slot < 0 || slot >= kMaxInstances || name == nullptr)
            return;
        std::strncpy (state->instances[slot].trackName, name, sizeof (state->instances[slot].trackName) - 1);
        state->instances[slot].trackName[sizeof (state->instances[slot].trackName) - 1] = '\0';
    }

    // Heartbeat only (message thread), so an instance whose host is not
    // processing audio keeps its slot and stays visible to the MCP server.
    void touch (int slot) noexcept
    {
        if (state == nullptr || slot < 0 || slot >= kMaxInstances)
            return;
        state->instances[slot].heartbeatMs.store (nowMs(), std::memory_order_release);
    }

    void updateTelemetry (int slot, int role, int busGroup, float lufs, float peakDb,
                          bool spaceOn, float sx, float sy, float sz, float bpm, bool playing) noexcept
    {
        if (state == nullptr || slot < 0 || slot >= kMaxInstances)
            return;
        auto& s = state->instances[slot];
        s.role.store (role, std::memory_order_relaxed);
        s.busGroup.store (busGroup, std::memory_order_relaxed);
        s.lufs.store (lufs, std::memory_order_relaxed);
        s.peakDb.store (peakDb, std::memory_order_relaxed);
        s.spaceOn.store (spaceOn ? 1 : 0, std::memory_order_relaxed);
        s.spaceX.store (sx, std::memory_order_relaxed);
        s.spaceY.store (sy, std::memory_order_relaxed);
        s.spaceZ.store (sz, std::memory_order_relaxed);
        s.bpm.store (bpm, std::memory_order_relaxed);
        s.playing.store (playing ? 1 : 0, std::memory_order_relaxed);
        s.heartbeatMs.store (nowMs(), std::memory_order_release);
    }

    uint32_t pushCommand (const McpCommand& c) noexcept
    {
        if (state == nullptr)
            return 0;
        const uint32_t nextSeq = state->cmdSeq.fetch_add (1, std::memory_order_acq_rel) + 1;
        auto& dst = state->cmds[nextSeq % kCmdRingSize];
        dst.targetSlot = c.targetSlot;
        dst.targetKind = c.targetKind;
        dst.cmd = c.cmd;
        dst.i0 = c.i0;
        dst.i1 = c.i1;
        dst.f0 = c.f0;
        dst.f1 = c.f1;
        dst.f2 = c.f2;
        dst.f3 = c.f3;
        dst.f4 = c.f4;
        std::memcpy (dst.notes, c.notes, sizeof (dst.notes));
        std::memcpy (dst.textA, c.textA, sizeof (dst.textA));
        dst.seq.store (nextSeq, std::memory_order_release);
        return nextSeq;
    }

    uint32_t latestCommandSeq() const noexcept
    {
        return state != nullptr ? state->cmdSeq.load (std::memory_order_acquire) : 0;
    }

    bool pollCommand (uint32_t& lastSeenSeq, int mySlot, InstanceKind myKind, McpCommand& out) const noexcept
    {
        if (state == nullptr)
            return false;
        const uint32_t cur = state->cmdSeq.load (std::memory_order_acquire);
        if (lastSeenSeq >= cur)
            return false;
        if (cur - lastSeenSeq > (uint32_t) kCmdRingSize)
            lastSeenSeq = cur - (uint32_t) kCmdRingSize;
        while (lastSeenSeq < cur)
        {
            ++lastSeenSeq;
            const auto& src = state->cmds[lastSeenSeq % kCmdRingSize];
            if (src.seq.load (std::memory_order_acquire) != lastSeenSeq)
                continue;
            const bool kindOk = (src.targetKind == 0 || src.targetKind == (int32_t) myKind);
            const bool slotOk = (src.targetSlot < 0 || src.targetSlot == mySlot);
            if (kindOk && slotOk)
            {
                out.targetSlot = src.targetSlot;
                out.targetKind = src.targetKind;
                out.cmd = src.cmd;
                out.i0 = src.i0;
                out.i1 = src.i1;
                out.f0 = src.f0;
                out.f1 = src.f1;
                out.f2 = src.f2;
                out.f3 = src.f3;
                out.f4 = src.f4;
                std::memcpy (out.notes, src.notes, sizeof (out.notes));
                std::memcpy (out.textA, src.textA, sizeof (out.textA));
                return true;
            }
        }
        return false;
    }

    void publishPattern (const char* name, double bpm, double lengthBeats,
                         const PatternNote* notes, int count, int targetSlot = -1, bool active = true) noexcept
    {
        if (state == nullptr)
            return;
        auto& p = state->pattern;
        p.active.store (0, std::memory_order_release);
        const int n = count < 0 ? 0 : (count > kMaxPatternNotes ? kMaxPatternNotes : count);
        if (n > 0 && notes != nullptr)
            std::memcpy (p.notes, notes, (size_t) n * sizeof (PatternNote));
        p.noteCount.store (n, std::memory_order_relaxed);
        p.lengthBeatsX1000.store (std::max (1000, (int32_t) (lengthBeats * 1000.0 + 0.5)), std::memory_order_relaxed);
        p.bpmX100.store ((int32_t) (bpm * 100.0 + 0.5), std::memory_order_relaxed);
        p.targetSlot.store (targetSlot, std::memory_order_relaxed);
        if (name != nullptr)
        {
            std::strncpy (p.name, name, sizeof (p.name) - 1);
            p.name[sizeof (p.name) - 1] = '\0';
        }
        p.seq.fetch_add (1, std::memory_order_release);
        p.active.store (active && n > 0 ? 1 : 0, std::memory_order_release);
    }

    void clearPattern() noexcept
    {
        if (state != nullptr)
            state->pattern.active.store (0, std::memory_order_release);
    }

    const SharedBridgeState* raw() const noexcept { return state; }

private:
    McpBridge() noexcept
    {
#if defined(_WIN32)
        mapping = CreateFileMappingW (INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                      0, (DWORD) sizeof (SharedBridgeState),
                                      L"Local\\BepAnhTrungMcpBridge_v1");
        if (mapping != nullptr)
        {
            const bool alreadyExisted = (GetLastError() == ERROR_ALREADY_EXISTS);
            void* view = MapViewOfFile (mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof (SharedBridgeState));
            if (view != nullptr)
            {
                state = reinterpret_cast<SharedBridgeState*> (view);
                if (! alreadyExisted && state->magic.load (std::memory_order_relaxed) != kBridgeMagic)
                {
                    std::memset (view, 0, sizeof (SharedBridgeState));
                    state->magic.store (kBridgeMagic, std::memory_order_release);
                }
                return;
            }
        }
#elif defined(__APPLE__) || defined(__linux__)
        shmFd = ::shm_open ("/BepAnhTrungMcpBridge_v1", O_CREAT | O_RDWR, 0666);
        if (shmFd >= 0)
        {
            if (::ftruncate (shmFd, (off_t) sizeof (SharedBridgeState)) == 0)
            {
                void* view = ::mmap (nullptr, sizeof (SharedBridgeState), PROT_READ | PROT_WRITE, MAP_SHARED, shmFd, 0);
                if (view != MAP_FAILED && view != nullptr)
                {
                    state = reinterpret_cast<SharedBridgeState*> (view);
                    if (state->magic.load (std::memory_order_acquire) != kBridgeMagic)
                    {
                        std::memset (view, 0, sizeof (SharedBridgeState));
                        state->magic.store (kBridgeMagic, std::memory_order_release);
                    }
                    return;
                }
            }
            ::close (shmFd);
            shmFd = -1;
        }
#endif
        state = &fallback;
    }

    ~McpBridge() noexcept
    {
#if defined(_WIN32)
        if (state != nullptr && state != &fallback)
            UnmapViewOfFile (state);
        if (mapping != nullptr)
            CloseHandle (mapping);
#elif defined(__APPLE__) || defined(__linux__)
        if (state != nullptr && state != &fallback)
            ::munmap (state, sizeof (SharedBridgeState));
        if (shmFd >= 0)
            ::close (shmFd);
#endif
    }

    SharedBridgeState* state = nullptr;
    SharedBridgeState fallback {};
#if defined(_WIN32)
    HANDLE mapping = nullptr;
#elif defined(__APPLE__) || defined(__linux__)
    int shmFd = -1;
#endif
};
} // namespace ttmix::mcp
