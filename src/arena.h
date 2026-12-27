// Memory blocks above 4 KB, for all threads, kept out of the Windows heap, which would fragment the address space.
// Up to 1 MB: first fit in chunks of 16 MB. Larger: straight from Windows, from the top of the address space down.
#pragma once
#include <windows.h>
#include <intrin.h>
#include <string.h>

namespace arena
{
    using U = unsigned;

    enum : U
    {
        UNIT = 1024,
        UNITS = 16384,
        SIZE = UNIT * UNITS,
        MOST = 1u << 20,
        CHUNKS = 250,
        SHARED = 254, // lists of trees.h, freed through let
        LARGE = 255
    };

    // size: length in units of the block or gap that starts here; a gap also has it at its last unit
    struct Chunk
    {
        BYTE* at;
        U used, longest; // longest: upper limit for the gaps
        U gap[UNITS / 32]; // one bit where a gap starts
        WORD size[UNITS];
    };

    static Chunk* chunk[CHUNKS];
    static BYTE owner[65536]; // for each 64 KB of address space: chunk + 1, SHARED, LARGE, or 0 = not ours
    static U bigsize[65536];
    static SRWLOCK lock = SRWLOCK_INIT;
    static U nchunks, nextshift;
    static volatile LONG bigs; // MB in large blocks
    static void (*let)(void*);

    static U piece(const void* p)
    {
        return reinterpret_cast<U>(p) >> 16;
    }

    static void addgap(Chunk& c, U at, U n)
    {
        c.gap[at >> 5] |= 1u << (at & 31);
        c.size[at] = c.size[at + n - 1] = static_cast<WORD>(n);
        if (n > c.longest)
            c.longest = n;
    }

    static void removegap(Chunk& c, U at)
    {
        c.gap[at >> 5] &= ~(1u << (at & 31));
    }

    static bool isgap(const Chunk& c, U at)
    {
        return c.gap[at >> 5] >> (at & 31) & 1;
    }

    // first gap with room for n units, or UNITS
    static U findgap(Chunk& c, U n)
    {
        U longest = 0;
        for (U w = 0; w < UNITS / 32; w++)
            for (U bits = c.gap[w]; bits; bits &= bits - 1)
            {
                unsigned long bit;
                _BitScanForward(&bit, bits);
                U at = w * 32 + bit;
                if (c.size[at] >= n)
                    return at;
                if (c.size[at] > longest)
                    longest = c.size[at];
            }
        c.longest = longest;
        return UNITS;
    }

    static U addchunk()
    {
        U k = 0;
        while (k < CHUNKS && chunk[k] && chunk[k]->at)
            k++;
        if (k == CHUNKS)
            return k;
        if (!chunk[k])
            chunk[k] = static_cast<Chunk*>(VirtualAlloc(nullptr, sizeof(Chunk), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        if (!chunk[k])
            return CHUNKS;
        Chunk& c = *chunk[k];
        c.at = static_cast<BYTE*>(VirtualAlloc(nullptr, SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        if (!c.at)
            return CHUNKS;
        c.used = c.longest = 0;
        memset(c.gap, 0, sizeof c.gap);
        addgap(c, 0, UNITS);
        memset(owner + piece(c.at), static_cast<int>(k + 1), SIZE >> 16);
        nchunks++;
        return k;
    }

    // An empty chunk goes back to Windows, unless it is the only empty one
    static void release(Chunk& c, U at)
    {
        U n = c.size[at];
        c.used -= n;
        if (at + n < UNITS && isgap(c, at + n))
        {
            removegap(c, at + n);
            n += c.size[at + n];
        }
        if (at)
        {
            U before = c.size[at - 1];
            if (before && before <= at && isgap(c, at - before) && c.size[at - before] == before)
            {
                at -= before;
                n += before;
            }
        }
        addgap(c, at, n);
        if (c.used)
            return;
        for (U k = 0; k < CHUNKS && chunk[k]; k++)
            if (chunk[k] != &c && chunk[k]->at && !chunk[k]->used)
            {
                memset(owner + piece(c.at), 0, SIZE >> 16);
                VirtualFree(c.at, 0, MEM_RELEASE);
                c.at = nullptr;
                nchunks--;
                return;
            }
    }

    static void* takelarge(size_t bytes)
    {
        if (bytes > 0xfff00000)
            return nullptr;
        void* p = VirtualAlloc(nullptr, bytes, MEM_RESERVE | MEM_COMMIT | MEM_TOP_DOWN, PAGE_READWRITE);
        if (!p)
            return nullptr;
        owner[piece(p)] = LARGE;
        bigsize[piece(p)] = bytes;
        InterlockedExchangeAdd(&bigs, static_cast<LONG>(bytes >> 20));
        return p;
    }

    static void* take(size_t bytes)
    {
        if (bytes > MOST)
            return takelarge(bytes);
        U units = (bytes + UNIT - 1) / UNIT;
        AcquireSRWLockExclusive(&lock);
        U k = 0, at = UNITS;
        for (; k < CHUNKS && chunk[k]; k++)
            if (chunk[k]->at && chunk[k]->longest >= units && (at = findgap(*chunk[k], units)) < UNITS)
                break;
        if (at == UNITS)
        {
            k = addchunk();
            at = 0;
        }
        BYTE* p = nullptr;
        if (k < CHUNKS)
        {
            Chunk& c = *chunk[k];
            U room = c.size[at];
            removegap(c, at);
            if (room > units)
                addgap(c, at + units, room - units);
            c.size[at] = static_cast<WORD>(units);
            c.size[at + units - 1] = units > 1 ? 0 : 1;
            c.used += units;
            // vary the offset, or all blocks would compete for the same few cache sets
            U spare = (units * UNIT - bytes) / 64, shift = nextshift++ & 15;
            p = c.at + at * UNIT + (shift < spare ? shift : spare) * 64;
        }
        ReleaseSRWLockExclusive(&lock);
        return p;
    }

    static bool ours(const void* p)
    {
        return owner[piece(p)] != 0;
    }

    static void give(void* p)
    {
        U i = piece(p), k = owner[i];
        if (k == LARGE)
        {
            InterlockedExchangeAdd(&bigs, -static_cast<LONG>(bigsize[i] >> 20));
            owner[i] = 0;
            VirtualFree(p, 0, MEM_RELEASE);
            return;
        }
        if (k == SHARED)
        {
            let(p);
            return;
        }
        AcquireSRWLockExclusive(&lock);
        Chunk& c = *chunk[k - 1];
        release(c, (static_cast<BYTE*>(p) - c.at) / UNIT);
        ReleaseSRWLockExclusive(&lock);
    }

    // bytes that fit from p on
    static size_t room(const void* p)
    {
        U i = piece(p), k = owner[i];
        if (k == LARGE)
            return bigsize[i];
        if (k == SHARED)
            return 0;
        const Chunk& c = *chunk[k - 1];
        U off = static_cast<const BYTE*>(p) - c.at;
        return c.size[off / UNIT] * UNIT - off % UNIT;
    }
}
