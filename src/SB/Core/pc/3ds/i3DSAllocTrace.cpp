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
    void linearFree(void*);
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
    unsigned sInUse; // bytes in the recorded blocks
    unsigned sPeak;  // the most sInUse has been since the last dump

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
        else
        {
            sInUse -= sTable[i].size;
        }
        sInUse += (unsigned)size;
        sPeak = sInUse > sPeak ? sInUse : sPeak;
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
        sInUse -= sTable[i].size;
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

    int ByAddress(const void* a, const void* b)
    {
        const size_t x = (size_t)((const Entry*)a)->ptr;
        const size_t y = (size_t)((const Entry*)b)->ptr;
        return x < y ? -1 : x > y ? 1 : 0;
    }

    // Where the heap's room went: the recorded blocks by address (what is
    // between two of them is free, or the C library's own), the biggest gaps,
    // the big blocks and the ones at the top (they keep the heap from
    // shrinking), and by quarter of the heap the callers holding the most.
    // `label` NULL: an allocation failed, and all of it is logged; otherwise a
    // level's start, and a summary.
    void Map(const char* label, size_t want, void* caller)
    {
        static bool sInside;
        if (sInside || sTable == NULL)
        {
            return;
        }
        sInside = true;
        const bool full = label == NULL;
        const struct mallinfo mi = mallinfo();
        Lock();
        Entry* list = (Entry*)linearAlloc(sizeof(Entry) * (sCount + 1));
        unsigned n = 0;
        for (unsigned i = 0; list != NULL && i < kCap; i++)
        {
            if (sTable[i].ptr != NULL)
            {
                list[n++] = sTable[i];
            }
        }
        const unsigned inUse = sInUse;
        const unsigned peak = sPeak;
        const unsigned epoch = sEpoch;
        Unlock();

        if (full)
        {
            printf("tssm: alloctrace: out of memory: %u bytes asked for by %p in epoch %u; "
                   "recorded %u KB in use (%u KB at most since the last level's start); malloc: "
                   "%u KB in use, %u KB obtained, %u KB of it free\n",
                   (unsigned)want, caller, epoch, inUse >> 10, peak >> 10,
                   (unsigned)mi.uordblks >> 10, (unsigned)mi.arena >> 10,
                   (unsigned)mi.fordblks >> 10);
        }
        else
        {
            printf("tssm: alloctrace: %s: map: malloc %u KB in use, %u KB obtained, %u KB of it "
                   "free\n",
                   label, (unsigned)mi.uordblks >> 10, (unsigned)mi.arena >> 10,
                   (unsigned)mi.fordblks >> 10);
        }
        if (list == NULL || n == 0)
        {
            printf("tssm: alloctrace: no room for the map\n");
            fflush(stdout);
            if (list != NULL)
            {
                linearFree(list);
            }
            sInside = false;
            return;
        }
        qsort(list, n, sizeof(Entry), ByAddress);
        printf("tssm: alloctrace: map: %u blocks from %p to %p\n", n, list[0].ptr,
               (void*)((char*)list[n - 1].ptr + list[n - 1].size));

        // The biggest gaps between recorded blocks.
        enum
        {
            kGaps = 12
        };
        unsigned gapAt[kGaps];
        unsigned gapLen[kGaps];
        memset(gapLen, 0, sizeof(gapLen));
        memset(gapAt, 0, sizeof(gapAt));
        unsigned gapsOver64k = 0;
        unsigned gapBytesOver64k = 0;
        for (unsigned i = 0; i + 1 < n; i++)
        {
            const size_t end = (size_t)list[i].ptr + list[i].size;
            const size_t next = (size_t)list[i + 1].ptr;
            const unsigned len = next > end ? (unsigned)(next - end) : 0;
            if (len >= 65536)
            {
                gapsOver64k++;
                gapBytesOver64k += len;
            }
            unsigned least = 0;
            for (unsigned k = 1; k < kGaps; k++)
            {
                least = gapLen[k] < gapLen[least] ? k : least;
            }
            if (len > gapLen[least])
            {
                gapLen[least] = len;
                gapAt[least] = (unsigned)end;
            }
        }
        printf("tssm: alloctrace: map: %u gaps of 64 KB or more, %u KB in all; the biggest:\n",
               gapsOver64k, gapBytesOver64k >> 10);
        // Biggest first.
        for (unsigned k = 1; k < kGaps; k++)
        {
            for (unsigned j = k; j > 0 && gapLen[j] > gapLen[j - 1]; j--)
            {
                const unsigned len = gapLen[j];
                const unsigned at = gapAt[j];
                gapLen[j] = gapLen[j - 1];
                gapAt[j] = gapAt[j - 1];
                gapLen[j - 1] = len;
                gapAt[j - 1] = at;
            }
        }
        for (unsigned k = 0; k < kGaps; k++)
        {
            if (gapLen[k] != 0)
            {
                printf("tssm: alloctrace:   gap at 0x%08x: %u KB\n", gapAt[k], gapLen[k] >> 10);
            }
        }

        printf("tssm: alloctrace: map: blocks of %s or more, by address:\n",
               full ? "128 KB" : "1 MB");
        for (unsigned i = 0; i < n; i++)
        {
            if (list[i].size >= (full ? 131072u : 1048576u))
            {
                printf("tssm: alloctrace:   %p %u KB by %p (epoch %u)\n", list[i].ptr,
                       list[i].size >> 10, list[i].caller, list[i].epoch);
            }
        }
        const unsigned topBlocks = full ? 24 : 8;
        printf("tssm: alloctrace: map: the %u blocks at the top:\n", topBlocks);
        for (unsigned i = n > topBlocks ? n - topBlocks : 0; i < n; i++)
        {
            printf("tssm: alloctrace:   %p %u bytes by %p (epoch %u)\n", list[i].ptr,
                   list[i].size, list[i].caller, list[i].epoch);
        }

        const size_t lo = (size_t)list[0].ptr;
        const size_t hi = (size_t)list[n - 1].ptr + list[n - 1].size;
        for (unsigned q = full ? 0 : 2; q < 4; q++)
        {
            const size_t from = lo + (hi - lo) / 4 * q;
            const size_t to = q == 3 ? hi : lo + (hi - lo) / 4 * (q + 1);
            memset(sGroups, 0, sizeof(sGroups));
            unsigned groups = 0;
            unsigned total = 0;
            for (unsigned i = 0; i < n; i++)
            {
                const size_t a = (size_t)list[i].ptr;
                if (a < from || a >= to)
                {
                    continue;
                }
                total += list[i].size;
                unsigned h = ((unsigned)(size_t)list[i].caller * 2654435761u) >> 19;
                unsigned probes = 0;
                while (sGroups[h].caller != NULL && sGroups[h].caller != list[i].caller &&
                       probes < kGroups)
                {
                    h = (h + 1) & (kGroups - 1);
                    probes++;
                }
                if (probes >= kGroups)
                {
                    continue;
                }
                if (sGroups[h].caller == NULL)
                {
                    sGroups[h].caller = list[i].caller;
                    sSorted[groups++] = &sGroups[h];
                }
                sGroups[h].bytesNow += list[i].size;
                sGroups[h].countOld++;
            }
            printf("tssm: alloctrace: map: quarter %u (0x%08x-0x%08x): %u KB in blocks; the "
                   "callers holding the most:\n",
                   q, (unsigned)from, (unsigned)to, total >> 10);
            for (unsigned m = 0; m < (full ? 12u : 6u) && m < groups; m++)
            {
                unsigned best = m;
                for (unsigned k = m + 1; k < groups; k++)
                {
                    best = sSorted[k]->bytesNow > sSorted[best]->bytesNow ? k : best;
                }
                Group* t = sSorted[m];
                sSorted[m] = sSorted[best];
                sSorted[best] = t;
                printf("tssm: alloctrace:   %p %u KB in %u\n", sSorted[m]->caller,
                       sSorted[m]->bytesNow >> 10, sSorted[m]->countOld);
            }
        }
        linearFree(list);
        fflush(stdout);
        sInside = false;
    }
} // namespace

extern "C"
{
    void* __wrap_malloc(size_t n)
    {
        void* p = __real_malloc(n);
        if (p == NULL && n != 0)
        {
            Map(NULL, n, __builtin_return_address(0));
        }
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
        if (p == NULL && n != 0)
        {
            Map(NULL, n, __builtin_return_address(0));
        }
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
        if (p == NULL && n != 0)
        {
            Map(NULL, n, caller);
        }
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
            Map(NULL, n, __builtin_return_address(0));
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
            Map(NULL, n, __builtin_return_address(0));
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
    const unsigned inUse = sInUse;
    const unsigned peak = sPeak;
    sPeak = sInUse;
    Unlock();

    printf("tssm: alloctrace: %s: %u KB in the recorded blocks, %u KB at most since the last "
           "level's start\n",
           label, inUse >> 10, peak >> 10);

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
    // After the callers above: the map reuses their tables.
    Map(label, 0, NULL);
}
