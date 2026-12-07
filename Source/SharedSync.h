#pragma once

// Lock-free cross-plugin Song Key / Scale / BPM bridge shared across Bep Anh Trung (VST3/Standalone)
// and Bep Anh Trung 2 (VST3/Standalone) via OS named shared memory.
// Zero allocations after first access; safe to read/write atomically.

#include <atomic>
#include <cstdint>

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

namespace ttmix
{
struct SharedSongState
{
    std::atomic<uint32_t> magic { 0 };
    std::atomic<uint32_t> seq { 0 };
    std::atomic<int32_t> keyTonic { -1 };   // -1 = unset, 0..11 = C..B
    std::atomic<int32_t> isMinor { 1 };     // 0 = Major, 1 = Minor
    std::atomic<int32_t> bpmX100 { 0 };     // BPM * 100 (e.g. 12800 = 128.00 BPM)
};

class SharedSync
{
public:
    static SharedSync& get() noexcept
    {
        static SharedSync inst;
        return inst;
    }

    void publishSong (int keyTonic, bool isMinor, double bpm) noexcept
    {
        if (state == nullptr)
            return;
        state->keyTonic.store (keyTonic, std::memory_order_relaxed);
        state->isMinor.store (isMinor ? 1 : 0, std::memory_order_relaxed);
        state->bpmX100.store ((int32_t) (bpm * 100.0 + 0.5), std::memory_order_relaxed);
        state->seq.fetch_add (1, std::memory_order_release);
    }

    struct Snapshot
    {
        uint32_t seq = 0;
        int keyTonic = -1;
        bool isMinor = true;
        double bpm = 0.0;
        bool valid = false;
    };

    Snapshot readSong() const noexcept
    {
        Snapshot s;
        if (state == nullptr)
            return s;
        s.seq = state->seq.load (std::memory_order_acquire);
        s.keyTonic = state->keyTonic.load (std::memory_order_relaxed);
        s.isMinor = state->isMinor.load (std::memory_order_relaxed) != 0;
        s.bpm = (double) state->bpmX100.load (std::memory_order_relaxed) / 100.0;
        s.valid = (s.seq > 0 && s.keyTonic >= 0 && s.keyTonic < 12);
        return s;
    }

private:
    SharedSync() noexcept
    {
#if defined(_WIN32)
        mapping = CreateFileMappingW (INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                      0, (DWORD) sizeof (SharedSongState),
                                      L"Local\\BepAnhTrungSharedSync_v1");
        if (mapping != nullptr)
        {
            const bool alreadyExisted = (GetLastError() == ERROR_ALREADY_EXISTS);
            void* view = MapViewOfFile (mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof (SharedSongState));
            if (view != nullptr)
            {
                state = reinterpret_cast<SharedSongState*> (view);
                if (! alreadyExisted && state->magic.load (std::memory_order_relaxed) != 0x42415432u)
                {
                    state->seq.store (0, std::memory_order_relaxed);
                    state->keyTonic.store (-1, std::memory_order_relaxed);
                    state->isMinor.store (1, std::memory_order_relaxed);
                    state->bpmX100.store (0, std::memory_order_relaxed);
                    state->magic.store (0x42415432u, std::memory_order_release);
                }
                return;
            }
        }
#elif defined(__APPLE__) || defined(__linux__)
        shmFd = ::shm_open ("/BepAnhTrungSharedSync_v1", O_CREAT | O_RDWR, 0666);
        if (shmFd >= 0)
        {
            if (::ftruncate (shmFd, (off_t) sizeof (SharedSongState)) == 0)
            {
                void* view = ::mmap (nullptr, sizeof (SharedSongState), PROT_READ | PROT_WRITE, MAP_SHARED, shmFd, 0);
                if (view != MAP_FAILED && view != nullptr)
                {
                    state = reinterpret_cast<SharedSongState*> (view);
                    if (state->magic.load (std::memory_order_acquire) != 0x42415432u)
                    {
                        state->seq.store (0, std::memory_order_relaxed);
                        state->keyTonic.store (-1, std::memory_order_relaxed);
                        state->isMinor.store (1, std::memory_order_relaxed);
                        state->bpmX100.store (0, std::memory_order_relaxed);
                        state->magic.store (0x42415432u, std::memory_order_release);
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

    ~SharedSync() noexcept
    {
#if defined(_WIN32)
        if (state != nullptr && state != &fallback)
            UnmapViewOfFile (state);
        if (mapping != nullptr)
            CloseHandle (mapping);
#elif defined(__APPLE__) || defined(__linux__)
        if (state != nullptr && state != &fallback)
            ::munmap (state, sizeof (SharedSongState));
        if (shmFd >= 0)
            ::close (shmFd);
#endif
    }

    SharedSongState* state = nullptr;
    SharedSongState fallback;
#if defined(_WIN32)
    HANDLE mapping = nullptr;
#elif defined(__APPLE__) || defined(__linux__)
    int shmFd = -1;
#endif
};
} // namespace ttmix
