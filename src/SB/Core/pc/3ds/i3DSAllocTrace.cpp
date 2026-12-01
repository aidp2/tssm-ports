// A diagnostic build only (cmake -DTSSM_3DS_ALLOCTRACE=ON), never a release:
// every malloc, calloc, realloc, memalign and operator new of the game is
// recorded with the code that asked for it and the level it was asked in, so
// that what a level leaves behind can be named (i3DSAllocTrace.h). The table
// lives in the linear heap, so the C heap's figures stay the game's own.
// Blocks the C library takes for itself (strdup, its own stdio buffers) are
// not seen; freeing one is passed on untouched.

#include "i3DSAllocTrace.h"

#include <malloc.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/reent.h>

extern "C"
{
    void* __real_malloc(size_t);
    void __real_free(void*);
    void* __real_realloc(void*, size_t);
    void* __real_calloc(size_t, size_t);
    void* __real_memalign(size_t, size_t);
    void __malloc_lock(struct _reent*);
    void __malloc_unlock(struct _reent*);
    void* linearAlloc(size_t);
}

namespace
{
    struct Entry
    {
        void* ptr; // NULL: empty
        unsigned size;
        void* caller;
        unsigned epoch;
    };

    const unsigned kBits = 19;
    const unsigned kCap = 1u << kBits; // 8 MB of linear heap
    Entry* sTable;
    unsigned sCount;
    unsigned sLost; // not recorded: the table was full or not there
    unsigned sEpoch;
    bool sTried;

    unsigned Slot(void* p)
    {
        return ((unsigned)(size_t)p * 2654435761u) >> (32 - kBits);
    }

    void Lock()
    {
        __malloc_lock(_REENT);
    }

    void Unlock()
    {
        __malloc_unlock(_REENT);
    }

    void Add(void* p, size_t size, void* caller)
    {
        if (p == NULL)
        {
            return;
        }
        Lock();
        if (sTable == NULL && !sTried)
        {
            sTried = true;
            sTable = (Entry*)linearAlloc(sizeof(Entry) * kCap);
            if (sTable != NULL)
            {
                memset(sTable, 0, sizeof(Entry) * kCap);
            }
        }
        if (sTable == NULL || sCount + 1 >= kCap - kCap / 8)
        {
            sLost++;
            Unlock();
            return;
        }
        unsigned i = Slot(p);
        while (sTable[i].ptr != NULL && sTable[i].ptr != p)
        {
            i = (i + 1) & (kCap - 1);
        }
        if (sTable[i].ptr == NULL)
        {
            sCount++;
        }
        sTable[i].ptr = p;
        sTable[i].size = (unsigned)size;
        sTable[i].caller = caller;
        sTable[i].epoch = sEpoch;
        Unlock();
    }

    // Backward-shift deletion keeps linear probing's chains whole.
    void Remove(void* p)
    {
        if (p == NULL || sTable == NULL)
        {
            return;
        }
        Lock();
        unsigned i = Slot(p);
        while (sTable[i].ptr != NULL && sTable[i].ptr != p)
        {
            i = (i + 1) & (kCap - 1);
        }
        if (sTable[i].ptr == NULL)
        {
            Unlock();
            return;
        }
        sCount--;
        unsigned j = i;
        for (;;)
        {
            sTable[i].ptr = NULL;
            for (;;)
            {
                j = (j + 1) & (kCap - 1);
                if (sTable[j].ptr == NULL)
                {
                    Unlock();
                    return;
                }
                const unsigned k = Slot(sTable[j].ptr);
                // Move j to i unless its home k lies cyclically in (i, j].
                const bool between = i <= j ? (i < k && k <= j) : (i < k || k <= j);
                if (!between)
                {
                    break;
                }
            }
            sTable[i] = sTable[j];
            i = j;
        }
    }

    struct Group
    {
        void* caller;
        unsigned bytesOld; // from an earlier epoch than the current one, not the first
        unsigned countOld;
        unsigned bytesFirst; // from epoch 0 (the start and the first level)
        unsigned bytesNow;
        unsigned minEpoch;
    };

    const unsigned kGroups = 8192;
    Group sGroups[kGroups];
    Group* sSorted[kGroups];
} // namespace

extern "C"
{
    void* __wrap_malloc(size_t n)
    {
        void* p = __real_malloc(n);
        Add(p, n, __builtin_return_address(0));
        return p;
    }

    void* __wrap_calloc(size_t a, size_t b)
    {
        void* p = __real_calloc(a, b);
        Add(p, a * b, __builtin_return_address(0));
        return p;
    }

    void* __wrap_memalign(size_t align, size_t n)
    {
        void* p = __real_memalign(align, n);
        Add(p, n, __builtin_return_address(0));
        return p;
    }

    void* __wrap_aligned_alloc(size_t align, size_t n)
    {
        void* p = __real_memalign(align, n);
        Add(p, n, __builtin_return_address(0));
        return p;
    }

    int __wrap_posix_memalign(void** out, size_t align, size_t n)
    {
        void* p = __real_memalign(align, n);
        if (p == NULL)
        {
            return 12; // ENOMEM
        }
        Add(p, n, __builtin_return_address(0));
        *out = p;
        return 0;
    }

    void* __wrap_realloc(void* old, size_t n)
    {
        void* caller = __builtin_return_address(0);
        void* p = __real_realloc(old, n);
        if (p != NULL || n == 0)
        {
            Remove(old);
        }
        Add(p, n, caller);
        return p;
    }

    void __wrap_free(void* p)
    {
        Remove(p);
        __real_free(p);
    }

    // The C library frees with _free_r what it was given by malloc: fclose
    // a setvbuf buffer. Seen too, or such a block would stay listed.
    void __real__free_r(struct _reent*, void*);
    void __wrap__free_r(struct _reent* r, void* p)
    {
        Remove(p);
        __real__free_r(r, p);
    }

    void* __wrap__Znwj(size_t n)
    {
        void* p = __real_malloc(n != 0 ? n : 1);
        if (p == NULL)
        {
            abort();
        }
        Add(p, n, __builtin_return_address(0));
        return p;
    }

    void* __wrap__Znaj(size_t n)
    {
        void* p = __real_malloc(n != 0 ? n : 1);
        if (p == NULL)
        {
            abort();
        }
        Add(p, n, __builtin_return_address(0));
        return p;
    }

    void* __wrap__ZnwjRKSt9nothrow_t(size_t n, const std::nothrow_t&)
    {
        void* p = __real_malloc(n != 0 ? n : 1);
        Add(p, n, __builtin_return_address(0));
        return p;
    }

    void* __wrap__ZnajRKSt9nothrow_t(size_t n, const std::nothrow_t&)
    {
        void* p = __real_malloc(n != 0 ? n : 1);
        Add(p, n, __builtin_return_address(0));
        return p;
    }
}

void iAllocTraceSetEpoch(unsigned epoch)
{
    Lock();
    sEpoch = epoch;
    Unlock();
}

void iAllocTraceDump(const char* label, unsigned top)
{
    if (sTable == NULL)
    {
        printf("tssm: alloctrace: %s: no table\n", label);
        return;
    }
    Lock();
    memset(sGroups, 0, sizeof(sGroups));
    unsigned byEpoch[64];
    unsigned cntEpoch[64];
    memset(byEpoch, 0, sizeof(byEpoch));
    memset(cntEpoch, 0, sizeof(cntEpoch));
    unsigned groups = 0;
    unsigned overflow = 0;
    for (unsigned i = 0; i < kCap; i++)
    {
        const Entry& e = sTable[i];
        if (e.ptr == NULL)
        {
            continue;
        }
        const unsigned ep = e.epoch < 63 ? e.epoch : 63;
        byEpoch[ep] += e.size;
        cntEpoch[ep]++;
        unsigned h = ((unsigned)(size_t)e.caller * 2654435761u) >> 19; // 13 bits
        unsigned probes = 0;
        while (sGroups[h].caller != NULL && sGroups[h].caller != e.caller && probes < kGroups)
        {
            h = (h + 1) & (kGroups - 1);
            probes++;
        }
        if (probes >= kGroups)
        {
            overflow++;
            continue;
        }
        Group& g = sGroups[h];
        if (g.caller == NULL)
        {
            g.caller = e.caller;
            g.minEpoch = e.epoch;
            sSorted[groups++] = &g;
        }
        g.minEpoch = e.epoch < g.minEpoch ? e.epoch : g.minEpoch;
        if (e.epoch == sEpoch)
        {
            g.bytesNow += e.size;
        }
        else if (e.epoch == 0)
        {
            g.bytesFirst += e.size;
        }
        else
        {
            g.bytesOld += e.size;
            g.countOld++;
        }
    }
    const unsigned count = sCount;
    const unsigned lost = sLost;
    const unsigned epoch = sEpoch;
    Unlock();

    printf("tssm: alloctrace: %s: epoch %u, %u blocks recorded, %u not recorded, %u caller(s)%s\n",
           label, epoch, count, lost, groups, overflow ? " (some callers left out)" : "");
    for (unsigned e = 0; e <= epoch && e < 64; e++)
    {
        printf("tssm: alloctrace:   epoch %u: %u KB in %u blocks\n", e, byEpoch[e] >> 10,
               cntEpoch[e]);
    }
    // The callers holding the most from earlier levels (not the first).
    for (unsigned n = 0; n < top && n < groups; n++)
    {
        unsigned best = n;
        for (unsigned k = n + 1; k < groups; k++)
        {
            if (sSorted[k]->bytesOld > sSorted[best]->bytesOld)
            {
                best = k;
            }
        }
        Group* t = sSorted[n];
        sSorted[n] = sSorted[best];
        sSorted[best] = t;
        const Group& g = *sSorted[n];
        if (g.bytesOld == 0)
        {
            break;
        }
        printf("tssm: alloctrace:   old %p %u KB in %u (from epoch %u); first %u KB; now %u KB\n",
               g.caller, g.bytesOld >> 10, g.countOld, g.minEpoch, g.bytesFirst >> 10,
               g.bytesNow >> 10);
    }
    fflush(stdout);
}
