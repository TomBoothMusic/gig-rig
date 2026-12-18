#include "RtWatch.h"

// See RtWatch.h. Linux only, and only in a build made with -DGIGRIG_RT_WATCH=ON (the linker is then told to send every
// call of malloc and its family, and of pthread_mutex_lock, through the __wrap_ functions below).

#if GIGRIG_RT_WATCH

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <execinfo.h>
#include <new>
#include <pthread.h>

extern "C"
{
    void* __real_malloc (size_t);
    void* __real_calloc (size_t, size_t);
    void* __real_realloc (void*, size_t);
    void* __real_aligned_alloc (size_t, size_t);
    int __real_posix_memalign (void**, size_t, size_t);
    int __real_pthread_mutex_lock (pthread_mutex_t*);
}

namespace
{
    thread_local int depth = 0;       // how many Scopes stand on this thread
    thread_local int looking = 0;     // the watch's own work (and a Pause) is not watched

    constexpr int maxPlaces = 512;
    constexpr int maxFrames = 24;

    struct Place
    {
        std::atomic<unsigned long long> key { 0 };
        std::atomic<long long> times { 0 };
        void* frames[maxFrames] {};
        int numFrames = 0;
        char kind = '?';
    };

    Place places[maxPlaces];
    std::atomic<int> numPlaces { 0 };

    void caught (char kind) noexcept
    {
        if (depth <= 0 || looking > 0)
            return;

        ++looking;

        void* frames[maxFrames];
        const int n = backtrace (frames, maxFrames);

        unsigned long long key = 1469598103934665603ull;
        for (int i = 2; i < n && i < 10; ++i)
            key = (key ^ (unsigned long long) (size_t) frames[i]) * 1099511628211ull;
        key = (key ^ (unsigned long long) kind) * 1099511628211ull;
        if (key == 0)
            key = 1;

        for (int i = 0; i < maxPlaces; ++i)
        {
            auto& p = places[(size_t) ((key + (unsigned long long) i) % maxPlaces)];
            unsigned long long none = 0;

            if (p.key.load() == key || p.key.compare_exchange_strong (none, key))
            {
                if (p.times.fetch_add (1) == 0)
                {
                    std::memcpy (p.frames, frames, sizeof (void*) * (size_t) n);
                    p.numFrames = n;
                    p.kind = kind;
                    numPlaces.fetch_add (1);
                }
                break;
            }

            if (none == key)
            {
                p.times.fetch_add (1);
                break;
            }
        }

        --looking;
    }
}

extern "C"
{
    void* __wrap_malloc (size_t n)                              { caught ('m'); return __real_malloc (n); }
    void* __wrap_calloc (size_t a, size_t b)                    { caught ('m'); return __real_calloc (a, b); }
    void* __wrap_realloc (void* p, size_t n)                    { caught ('m'); return __real_realloc (p, n); }
    void* __wrap_aligned_alloc (size_t a, size_t n)             { caught ('m'); return __real_aligned_alloc (a, n); }
    int __wrap_posix_memalign (void** p, size_t a, size_t n)    { caught ('m'); return __real_posix_memalign (p, a, n); }
    int __wrap_pthread_mutex_lock (pthread_mutex_t* m)          { caught ('l'); return __real_pthread_mutex_lock (m); }
}

// The C++ library's own operator new calls malloc from inside the library, where the linker's wrap does not reach.
void* operator new (size_t n)                                   { caught ('m'); if (auto* p = __real_malloc (n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[] (size_t n)                                 { caught ('m'); if (auto* p = __real_malloc (n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new (size_t n, const std::nothrow_t&) noexcept   { caught ('m'); return __real_malloc (n ? n : 1); }
void* operator new[] (size_t n, const std::nothrow_t&) noexcept { caught ('m'); return __real_malloc (n ? n : 1); }

static void* alignedNew (size_t n, std::align_val_t a)
{
    caught ('m');
    void* p = nullptr;
    if (__real_posix_memalign (&p, (size_t) a < sizeof (void*) ? sizeof (void*) : (size_t) a, n ? n : 1) != 0)
        throw std::bad_alloc();
    return p;
}

void* operator new (size_t n, std::align_val_t a)               { return alignedNew (n, a); }
void* operator new[] (size_t n, std::align_val_t a)             { return alignedNew (n, a); }
void operator delete (void* p) noexcept                         { std::free (p); }
void operator delete[] (void* p) noexcept                       { std::free (p); }
void operator delete (void* p, size_t) noexcept                 { std::free (p); }
void operator delete[] (void* p, size_t) noexcept               { std::free (p); }
void operator delete (void* p, std::align_val_t) noexcept       { std::free (p); }
void operator delete[] (void* p, std::align_val_t) noexcept     { std::free (p); }
void operator delete (void* p, size_t, std::align_val_t) noexcept   { std::free (p); }
void operator delete[] (void* p, size_t, std::align_val_t) noexcept { std::free (p); }

namespace rtwatch
{
    Scope::Scope() noexcept     { ++depth; }
    Scope::~Scope()             { --depth; }
    Pause::Pause() noexcept     { ++looking; }
    Pause::~Pause()             { --looking; }

    int placesCaught() noexcept { return numPlaces.load(); }

    void writeList (const char* file)
    {
        ++looking;

        if (auto* f = std::fopen (file, "w"))
        {
            for (auto& p : places)
            {
                if (p.times.load() == 0)
                    continue;

                std::fprintf (f, "%s on the sound thread, %lld times:\n", p.kind == 'l' ? "A lock taken" : "Memory asked for", p.times.load());

                if (char** names = backtrace_symbols (p.frames, p.numFrames))
                {
                    for (int i = 2; i < p.numFrames; ++i)
                        std::fprintf (f, "    %s\n", names[i]);

                    std::free (names);
                }

                std::fprintf (f, "\n");
            }

            std::fclose (f);
        }

        --looking;
    }
}

#endif
