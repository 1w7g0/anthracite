// Faster malloc family and pow for the game, with the same results. Switches in anthracite.ini [fixes].
//   alloc   blocks up to 4 KB for the main thread, without locks; larger ones for all threads in arena.h
//   pow     exact shortcuts for squares and square roots
#pragma once
#include <windows.h>
#include <math.h>
#include "arena.h"

namespace fix
{
    using U = unsigned;
    static DWORD tid; // main thread; others take the original path

    // the one build of the game that our addresses belong to
    static bool known(HMODULE h)
    {
        BYTE* b = reinterpret_cast<BYTE*>(h);
        return reinterpret_cast<IMAGE_NT_HEADERS32*>(b + reinterpret_cast<IMAGE_DOS_HEADER*>(b)->e_lfanew)->OptionalHeader.SizeOfImage ==
               0xb2b000;
    }

    static __forceinline bool onmain()
    {
        return __readfsdword(0x24) == tid;
    }

    struct Stats
    {
        U alloc, remote, pages, pow, square, root;
    };

    static Stats cn;

    // Each 16 KB page holds blocks of one size with its own free list: things created together stay close.
    // Empty pages can serve any size again; 4 MB chunks of them go back to Windows.
    enum
    {
        MAXB = 4096,
        NSIZES = MAXB / 16 + 1,
        SHIFT = 14,
        PAGEBYTES = 1 << SHIFT,
        CHUNKPAGES = 256
    };

    struct Block
    {
        Block* next;
    };

    // c: block size / 16, 0 = not our memory
    struct Page
    {
        Block* free;
        WORD nfree, c;
        Page *next, *prev;
    };

    static Page page[1 << (32 - SHIFT)], *current[NSIZES], *head[NSIZES], *tail[NSIZES]; // queue: pages worth using again
    static Block* volatile remote[NSIZES]; // freed by other threads, collected by the main one
    static BYTE* chunk;
    static int chunkleft;
    // quarter, whole: blocks in a quarter page and in a page. part: the 4 MB chunk each 64 KB belongs to
    static WORD quarter[NSIZES], whole[NSIZES], part[65536];

    static struct
    {
        BYTE* at;
        int empty;
    } parts[1024];

    static Page* empty;
    static U nempty, nparts;
    static void*(__cdecl* r_malloc)(size_t);
    static void(__cdecl* r_free)(void*);
    static void*(__cdecl* r_calloc)(size_t, size_t);
    static void*(__cdecl* r_realloc)(void*, size_t);

    static __forceinline Page& pageof(void* p)
    {
        return page[reinterpret_cast<U>(p) >> SHIFT];
    }

    // empty: usable for any size again
    static void vacate(Page& pg)
    {
        BYTE* start = reinterpret_cast<BYTE*>(static_cast<U>(&pg - page) << SHIFT);
        pg.c = 0;
        pg.prev = nullptr;
        pg.next = empty;
        if (empty)
            empty->prev = &pg;
        empty = &pg;
        nempty++;
        auto& owner = parts[part[reinterpret_cast<U>(start) >> 16]];
        if (++owner.empty < CHUNKPAGES || nempty < 4 * CHUNKPAGES)
            return; // the last 16 MB stay
        for (U i = 0; i < CHUNKPAGES; i++)
        {
            Page& other = pageof(owner.at + i * PAGEBYTES);
            if (other.prev)
                other.prev->next = other.next;
            else
                empty = other.next;
            if (other.next)
                other.next->prev = other.prev;
            other.next = other.prev = nullptr;
            other.free = nullptr;
            other.nfree = 0;
        }
        nempty -= CHUNKPAGES;
        cn.pages -= CHUNKPAGES;
        VirtualFree(owner.at, 0, MEM_RELEASE);
        owner.at = nullptr;
        owner.empty = 0;
        nparts--;
    }

    // called when a quarter or all of the page is free
    static __declspec(noinline) void requeue(Page& pg)
    {
        U c = pg.c;
        if (pg.nfree == quarter[c] && quarter[c] != whole[c])
        {
            pg.next = nullptr;
            pg.prev = head[c] ? tail[c] : nullptr;
            if (head[c])
                tail[c]->next = &pg;
            else
                head[c] = &pg;
            tail[c] = &pg;
            return;
        }
        if (pg.nfree != whole[c])
            return;
        if (quarter[c] != whole[c])
        {
            if (pg.prev)
                pg.prev->next = pg.next;
            else
                head[c] = pg.next;
            if (pg.next)
                pg.next->prev = pg.prev;
            else
                tail[c] = pg.prev;
        }
        vacate(pg);
    }

    static __forceinline void give(Page& pg, void* p)
    {
        auto* b = static_cast<Block*>(p);
        b->next = pg.free;
        pg.free = b;
        U c = pg.c, nfree = ++pg.nfree;
        if ((nfree == quarter[c] || nfree == whole[c]) && &pg != current[c])
            requeue(pg);
    }

    // puts the free list in address order
    static void sortfree(Page& pg)
    {
        U n = PAGEBYTES / 16 / pg.c;
        BYTE isfree[PAGEBYTES / 16 + 1], *base = reinterpret_cast<BYTE*>(reinterpret_cast<U>(pg.free) & ~(PAGEBYTES - 1));
        memset(isfree, 0, n);
        for (Block* b = pg.free; b; b = b->next)
            isfree[(reinterpret_cast<BYTE*>(b) - base) / 16 / pg.c] = 1;
        Block** link = &pg.free;
        for (U i = 0; i < n; i++)
            if (isfree[i])
            {
                *link = reinterpret_cast<Block*>(base + i * pg.c * 16);
                link = &(*link)->next;
            }
        *link = nullptr;
    }

    static void collect(U c)
    {
        if (remote[c])
            for (Block *b = static_cast<Block*>(InterlockedExchangePointer(reinterpret_cast<void* volatile*>(&remote[c]), nullptr)), *n; b;
                 b = n)
            {
                n = b->next;
                give(pageof(b), b);
            }
    }

    // gives up current pages of sizes nobody uses any more
    static void idle()
    {
        for (U c = 1; c < NSIZES; c++)
        {
            collect(c);
            Page* pg = current[c];
            if (pg && pg->nfree == whole[c])
                current[c] = nullptr, vacate(*pg);
        }
    }

    static __declspec(noinline) void* refill(U c)
    {
        collect(c);
        Page* pg = current[c];
        if (!pg || !pg->free)
        {
            if (!whole[c])
                whole[c] = static_cast<WORD>(PAGEBYTES / 16 / c), quarter[c] = static_cast<WORD>(PAGEBYTES / 64 / c);
            if ((pg = head[c]) != nullptr)
            {
                head[c] = pg->next;
                if (pg->next)
                    pg->next->prev = nullptr;
                sortfree(*pg);
            }
            else
            {
                BYTE* at;
                if (empty)
                {
                    pg = empty;
                    empty = pg->next;
                    if (empty)
                        empty->prev = nullptr;
                    nempty--;
                    at = reinterpret_cast<BYTE*>(static_cast<U>(pg - page) << SHIFT);
                    parts[part[reinterpret_cast<U>(at) >> 16]].empty--;
                }
                else
                {
                    if (!chunkleft)
                    {
                        U k = 0;
                        while (k < 1024 && parts[k].at)
                            k++;
                        chunk = k < 1024 ? static_cast<BYTE*>(
                                               VirtualAlloc(nullptr, CHUNKPAGES * PAGEBYTES, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE))
                                         : nullptr;
                        if (!chunk)
                            return r_malloc(c * 16);
                        chunkleft = CHUNKPAGES;
                        parts[k].at = chunk;
                        parts[k].empty = 0;
                        nparts++;
                        for (U i = 0; i < CHUNKPAGES * PAGEBYTES >> 16; i++)
                            part[(reinterpret_cast<U>(chunk) >> 16) + i] = static_cast<WORD>(k);
                    }
                    at = chunk;
                    pg = &pageof(at);
                    chunk += PAGEBYTES;
                    chunkleft--;
                    cn.pages++;
                }
                pg->c = static_cast<WORD>(c);
                pg->nfree = whole[c];
                pg->next = pg->prev = nullptr;
                Block** link = &pg->free;
                for (U i = 0; i < pg->nfree; i++)
                {
                    *link = reinterpret_cast<Block*>(at + i * c * 16);
                    link = &(*link)->next;
                }
                *link = nullptr;
            }
            current[c] = pg;
        }
        Block* b = pg->free;
        pg->free = b->next;
        pg->nfree--;
        return b;
    }

    static void* __cdecl f_malloc(size_t n)
    {
        if (n > MAXB)
        {
            void* p = arena::take(n);
            return p ? p : r_malloc(n);
        }
        if (!onmain())
            return r_malloc(n);
        U c = n ? (n + 15) >> 4 : 1;
        cn.alloc++;
        Page* pg = current[c];
        if (pg && pg->free)
        {
            Block* b = pg->free;
            pg->free = b->next;
            pg->nfree--;
            return b;
        }
        return refill(c);
    }

    static void __cdecl f_free(void* p)
    {
        Page& pg = pageof(p);
        U c = pg.c;
        if (!c)
        {
            if (arena::ours(p))
                arena::give(p);
            else
                r_free(p);
            return;
        }
        if (onmain())
        {
            give(pg, p);
            return;
        }
        auto* b = static_cast<Block*>(p);
        InterlockedIncrement(reinterpret_cast<long*>(&cn.remote));
        for (Block* first = remote[c];;)
        {
            b->next = first;
            auto* old = static_cast<Block*>(InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(&remote[c]), b, first));
            if (old == first)
                return;
            first = old;
        }
    }

    static void* __cdecl f_calloc(size_t count, size_t each)
    {
        unsigned long long total = static_cast<unsigned long long>(count) * each;
        if (total > 0xffffffff || (total <= MAXB && !onmain()))
            return r_calloc(count, each);
        void* p = f_malloc(static_cast<size_t>(total));
        if (p && total <= arena::MOST) // larger ones come zeroed from Windows
            memset(p, 0, static_cast<size_t>(total));
        return p;
    }

    static void* __cdecl f_realloc(void* p, size_t n)
    {
        if (!p)
            return f_malloc(n);
        U c = pageof(p).c;
        bool large = !c && arena::ours(p);
        if (!c && !large)
            return r_realloc(p, n);
        if (!n)
        {
            f_free(p);
            return nullptr;
        }
        U have = large ? arena::room(p) : c * 16;
        if (n <= have && n + (large ? have / 4 : 64) > have)
            return p;
        void* moved = f_malloc(n);
        if (!moved)
            return nullptr;
        memcpy(moved, p, n < have ? n : have);
        f_free(p);
        return moved;
    }

    // arguments in xmm0 and xmm1, result in xmm0. The shortcuts are exact for values that fit a float
    static void* r_pow;
    static const double top = 3e38, two = 2.0, half = 0.5;

    static __declspec(naked) void f_pow()
    {
        __asm
        {
            mov eax, fs:[0x24]
            cmp eax, tid
            jne full
            inc cn.pow
            ucomisd xmm1, two
            jp full
            je square
            ucomisd xmm1, half
            jne full
            inc cn.root
            xorps xmm1, xmm1
            ucomisd xmm0, xmm1 // only for x > 0
            jbe rootfull
            ucomisd xmm0, top
            ja rootfull
            cvtsd2ss xmm1, xmm0
            cvtss2sd xmm1, xmm1
            ucomisd xmm1, xmm0
            jne rootfull
            sqrtsd xmm0, xmm0
            ret
        rootfull:
            movsd xmm1, half
            jmp full
        square:
            inc cn.square
            cvtsd2ss xmm1, xmm0
            cvtss2sd xmm1, xmm1
            ucomisd xmm1, xmm0
            jp squarefull
            jne squarefull
            mulsd xmm0, xmm0
            ret
        squarefull:
            movsd xmm1, two
        full:
            jmp r_pow
        }
    }
}
