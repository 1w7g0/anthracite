// Faster turn calculation with the same results. Main thread, between frames only.
// install() may be called again with another mask.
#pragma once
#include <windows.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include <emmintrin.h>
#include <intrin.h>
#pragma warning(push)
#pragma warning(disable : 4731 4740 4414)

namespace turn
{
    using U = unsigned;
    using U64 = unsigned long long;

    enum
    {
        PATH = 1, // path search, the main loop (0x4e6579)
        HOUSE = 2, // which building a point is in (0x7c0992)
        LOS = 4, // the table of known lines of sight (0x6130cf, 0x61319e)
        SHADOW = 8, // the original decides, ours is compared (cn.bad)
        POW = 16, // powers (0x504090)
        RAY = 32, // line of sight over the ground (0x4f46b7)
        BOX = 64, // whether a line crosses a building (0x7c1568)
        LINKS = 128, // costs between neighbouring 8 m squares (0x4e4780), on all cores while a map loads (0x4f1fc0)
        ROUTE = 256, // the rough path search over 8 m squares before PATH (0x500a50)
        ALL = PATH | HOUSE | LOS | POW | RAY | BOX | LINKS | ROUTE
    };

    struct Stats
    {
        U path, found, none, paused, handed; // PATH: searches and how they ended; handed: back to the original loop
        U64 opened, tiles, cycles; // nodes expanded, tiles priced, clock ticks
        U house; // HOUSE: questions
        U64 houses, inside; // buildings looked at, and those that needed their own test
        U los, loshit, losnew; // LOS: questions, answers found, times the index was built again
        U pow1, powhit, powmiss; // POW: powers of 1, from the table, worked out
        U ray; // RAY: lines
        U64 raystep; // points on them
        // LINKS: pairs of squares asked for, already worked out, worked out ahead, batches
        U link, linkhit, linkpairs, linkruns;
        U route, routeback; // ROUTE: searches, given back to the original loop
        U64 routeopened, routecycles; // squares expanded, clock ticks
        U cmp[7], bad[7]; // SHADOW: comparisons and differences for PATH, HOUSE, LOS, POW, RAY, LINKS, ROUTE
    };

    static Stats cn;
    static U shadow, tid, live;
    static BYTE* exe;

    template <class T>
    static __forceinline T& at(U va)
    {
        return *reinterpret_cast<T*>(exe + (va - 0x400000));
    }

    static __forceinline void* fn(U va)
    {
        return exe + (va - 0x400000);
    }

    // PATH. Works on the game's own nodes, but replaces its hash table by a grid of pages of 32 x 32 tiles that also
    // keeps each tile's price, and keeps the f values beside the heap. When a search is paused, the hash table and the
    // open list are filled in as the original would have left them; when it ends, both are cleared anyway.
    struct PNode
    {
        PNode* parent;
        int g, f, state;
        U id;
        WORD dir, pad;
    };

    struct Pool
    {
        U a;
        BYTE **blocks, **blocks_end, **blocks_cap;
        U d;
        U size, words, idx;
        BYTE *cur, *end;
        U bytes;
    };

    struct Params
    {
        int x0, x1, y0, y1, jitter, heading;
        U goal2;
        int cls, depth, limit, weight;
        BYTE strict, pad[3];
        struct Set* avoid;
    };

    struct SNode
    {
        SNode *left, *parent, *right;
        BYTE color, isnil;
        U key;
    };

    struct Set
    {
        SNode* head;
        U size;
    };

    struct HNode
    {
        HNode *next, *prev;
        U key;
        PNode* n;
    };

    struct Hash
    {
        U a;
        float load;
        HNode* head;
        U size;
    };

    struct Finder
    {
        U a;
        Pool* pool;
        Hash* hash;
        PNode **open, **open_end, **open_cap;
    };

    struct Tiles
    {
        BYTE* t;
        U a;
        BYTE* map;
        int w, h;
    };

    struct Cell
    {
        PNode* n;
        int cost;
    };

    enum
    {
        BLOCK = 0x98967f,
        UNKNOWN = static_cast<int>(0x80000000),
        PAGES = 1024,
        PERCHUNK = 64
    };

    struct Search
    {
        const Params* p;
        const Tiles* t;
        Set* avoid;
    };

    static bool has(const Set* s, U id)
    {
        SNode *b = s->head, *p = b->parent;
        while (!p->isnil)
            if (p->key >= id)
            {
                b = p;
                p = p->left;
            }
            else
                p = p->right;
        return !b->isnil && id >= b->key;
    }

    // what entering this tile costs, as in 0x4e6690-0x4e6917
    static int price(const Search& s, int x, int y)
    {
        const Params& p = *s.p;
        if (x < p.x0 || x >= p.x1 || y < p.y0 || y >= p.y1)
            return BLOCK;
        BYTE* t = s.t->t + (s.t->w * y + x) * 12;
        int cls = p.cls, c = at<int>(0xe72900 + (t[0] * 11 + cls) * 4);
        if (c < 0x270f && !cls && c > 0x3c)
            c = 0x3c;
        else if (c == BLOCK)
        {
            if (!at<BYTE>(0xa839ac + t[0] * 0xa8))
                return BLOCK;
            U* big = (static_cast<U*(__thiscall*)(void*, int, int)>(fn(0x4e4d80)))(s.t->map + 0x117018, x, y);
            if (at<int>(0xe72900 + (big[4] * 11 + cls) * 4) == BLOCK)
                return BLOCK;
            c = 0x270f;
        }
        U flags = *reinterpret_cast<U*>(t + 4), k = 0;
        if (cls)
        {
            k = flags >> 4 & 7;
            if ((k == 1 || k == 2) && at<int>(0xa83984 + (t[8] * 0x2a + cls) * 4) < BLOCK)
                k = 3;
        }
        if (s.avoid && has(s.avoid, static_cast<U>(x) << 15 | static_cast<U>(y)))
            return 0x2327;
        c += at<int>(0xaf0b00 + (cls + (flags >> 1 & 7) * 14) * 4);
        if (p.limit > 0 && k)
        {
            if (k <= 2)
            {
                if (!p.strict)
                    return BLOCK;
                c += 0x2ee0;
            }
            else
            {
                int d = static_cast<int>(k) - p.limit + 3;
                c += at<int>(0xc21640 + (d < 0 ? 0 : d > 9 ? 9 : d) * 4);
            }
        }
        return c > BLOCK ? BLOCK : c;
    }

    // as in 0x4e6ca2
    static PNode* new_node(Pool* q)
    {
        BYTE* r = q->cur;
        q->cur += q->size;
        if (q->cur < q->end)
            return reinterpret_cast<PNode*>(r);
        q->idx++;
        BYTE* c;
        if (q->idx < static_cast<U>(q->blocks_end - q->blocks))
            c = q->blocks[q->idx];
        else
        {
            U64 n = static_cast<U64>(q->words) * 8;
            c = (static_cast<BYTE*(__cdecl*)(U)>(fn(0x959a91)))(n >> 32 ? ~0u : static_cast<U>(n));
            if (q->blocks_end == q->blocks_cap)
                (static_cast<void(__thiscall*)(void*, void*, void*)>(fn(0x4e7dc0)))(&q->blocks, q->blocks_end, &c);
            else
                *q->blocks_end++ = c;
        }
        q->cur = c;
        q->end = c + q->bytes;
        return reinterpret_cast<PNode*>(r);
    }

    // the game's millisecond clock, as in 0x4e6f54
    static U elapsed()
    {
        if (!at<BYTE>(0xebcac8))
            (static_cast<void(__thiscall*)(void*)>(fn(0x752da0)))(fn(0xebcac8));
        if (at<BYTE>(0xebcac9))
            return (static_cast<U(__thiscall*)(void*)>(fn(0x752e10)))(fn(0xebcac8));
        using Q = BOOL(__stdcall*)(U64*);
        U64 t = 0, f = 0;
        if (!at<Q>(0x9d41e4)(&t) || !t)
            t = __rdtsc();
        f = at<U64>(0xebcae0);
        if (!f)
        {
            U64 h = 0;
            if (at<Q>(0x9d41e0)(&h) && h)
            {
                t *= 1000;
                f = h;
            }
            else
                f = at<U64>(0xebcae0);
        }
        return static_cast<U>(t / f) + at<U>(0xebcae8);
    }

    struct Move
    {
        int cell, heading, len, cross[8];
    };

    enum
    {
        ORIGINAL = 0,
        PAUSE = 1,
        FOUND = 2,
        NONE = 3
    };

    static U maxpages = 16384; // 128 MB; beyond that the original goes on from where we are

    // everything one search works with, so that several threads can each have their own
    struct Grid
    {
        Cell* chunk[1024];
        // page number + 1 for each 32 x 32 tiles, with 8 tiles of margin on every side
        WORD page_index[PAGES + 1][PAGES + 1];
        U *used_pages, page_count, page_cap;
        PNode** heap_node;
        int* heap_f;
        U heap_n, heap_cap;
        U64 opened, tiles;
        // nothing is handed back to the game
        bool keep;

        __forceinline Cell* page(U k)
        {
            return chunk[k / PERCHUNK] + (k % PERCHUNK) * 1024;
        }

        Cell* new_page(U px, U py)
        {
            U k = page_count;
            if (k >= maxpages)
                return nullptr;
            if (k == page_cap)
            {
                U c = page_cap ? page_cap * 2 : 256;
                U* q = static_cast<U*>(realloc(used_pages, c * 4));
                if (!q)
                    return nullptr;
                used_pages = q;
                page_cap = c;
            }
            if (!chunk[k / PERCHUNK] && !(chunk[k / PERCHUNK] = static_cast<Cell*>(VirtualAlloc(nullptr, PERCHUNK * 1024 * sizeof(Cell),
                                                                                                MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE))))
                return nullptr;
            Cell* c = page(k);
            __m128i v = _mm_set_epi32(UNKNOWN, 0, UNKNOWN, 0);
            for (int i = 0; i < 1024; i += 8)
            {
                _mm_store_si128(reinterpret_cast<__m128i*>(c + i), v);
                _mm_store_si128(reinterpret_cast<__m128i*>(c + i + 2), v);
                _mm_store_si128(reinterpret_cast<__m128i*>(c + i + 4), v);
                _mm_store_si128(reinterpret_cast<__m128i*>(c + i + 6), v);
            }
            used_pages[page_count++] = px << 16 | py;
            page_index[px][py] = static_cast<WORD>(k + 1);
            return c;
        }

        // x, y from -8 to 32767 + 8; null: no memory
        __forceinline Cell* cell(int x, int y)
        {
            U a = x + 8, b = y + 8, k = page_index[a >> 5][b >> 5];
            Cell* c = k ? page(k - 1) : new_page(a >> 5, b >> 5);
            return c ? c + ((a & 31) << 5 | (b & 31)) : nullptr;
        }

        void clear()
        {
            // keep 32 MB
            if (page_count > 4096)
                for (U k = 4096 / PERCHUNK; k < 1024 && chunk[k]; k++)
                    VirtualFree(chunk[k], 0, MEM_RELEASE), chunk[k] = nullptr;
            while (page_count)
            {
                U k = used_pages[--page_count];
                page_index[k >> 16][k & 0xffff] = 0;
            }
            heap_n = 0;
        }

        __forceinline void sift_up(U i, PNode* n, int f)
        {
            while (i)
            {
                U q = (i - 1) >> 1;
                if (heap_f[q] <= f)
                    break;
                heap_f[i] = heap_f[q];
                heap_node[i] = heap_node[q];
                i = q;
            }
            heap_f[i] = f;
            heap_node[i] = n;
        }

        // space for n more open nodes
        bool reserve(U n)
        {
            if (heap_n + n <= heap_cap)
                return true;
            U c = heap_cap ? heap_cap * 2 : 4096;
            while (c < heap_n + n)
                c *= 2;
            auto** a = static_cast<PNode**>(realloc(heap_node, c * 4));
            if (a)
                heap_node = a;
            int* b = static_cast<int*>(realloc(heap_f, c * 4));
            if (b)
                heap_f = b;
            if (!a || !b)
                return false;
            heap_cap = c;
            return true;
        }

        // as 0x4e7b80 and the shortening after it
        __forceinline void pop()
        {
            // n + 1 entries were there; the last one is placed again
            U n = --heap_n;
            if (!n)
                return;
            PNode* node = heap_node[n];
            int node_f = heap_f[n];
            U hole = 0, last = n - 1, half = last >> 1;
            while (hole < half)
            {
                U child = 2 * hole + 2;
                child -= heap_f[child] > heap_f[child - 1];
                heap_f[hole] = heap_f[child];
                heap_node[hole] = heap_node[child];
                hole = child;
            }
            if (hole == half && !(n & 1))
            {
                heap_f[hole] = heap_f[last];
                heap_node[hole] = heap_node[last];
                hole = last;
            }
            sift_up(hole, node, node_f);
        }

        // position in the heap; heap_n: not there
        __forceinline U find(PNode* n)
        {
            __m128i wanted = _mm_set1_epi32(reinterpret_cast<int>(n));
            U i = 0;
            for (; i + 16 <= heap_n; i += 16)
            {
                __m128i a = _mm_cmpeq_epi32(_mm_loadu_si128(reinterpret_cast<__m128i*>(heap_node + i)), wanted),
                        b = _mm_cmpeq_epi32(_mm_loadu_si128(reinterpret_cast<__m128i*>(heap_node + i + 4)), wanted),
                        c = _mm_cmpeq_epi32(_mm_loadu_si128(reinterpret_cast<__m128i*>(heap_node + i + 8)), wanted),
                        d = _mm_cmpeq_epi32(_mm_loadu_si128(reinterpret_cast<__m128i*>(heap_node + i + 12)), wanted);
                U m = _mm_movemask_epi8(_mm_packs_epi16(_mm_packs_epi32(a, b), _mm_packs_epi32(c, d)));
                if (m)
                {
                    DWORD r;
                    _BitScanForward(&r, m);
                    return i + r;
                }
            }
            while (i < heap_n && heap_node[i] != n)
                i++;
            return i;
        }

        // leaves the game's containers as the original would have at the top of its loop
        void hand_back(Finder* s, U idx, BYTE* cur)
        {
            // nodes made here, in the order they were made
            Pool* q = s->pool;

            struct
            {
                U id;
                PNode* n;
            } kv;

            U ret[2];
            BYTE* c = cur;
            while (c != q->cur)
            {
                auto* n = reinterpret_cast<PNode*>(c);
                kv.id = n->id;
                kv.n = n;
                (static_cast<void(__thiscall*)(void*, void*, void*)>(fn(0x4e7f20)))(s->hash, ret, &kv);
                c += q->size;
                if (c >= q->blocks[idx] + q->bytes)
                    c = q->blocks[++idx];
            }
            s->open_end = s->open;
            for (U i = 0; i < heap_n; i++)
                if (s->open_end == s->open_cap)
                    (static_cast<void(__thiscall*)(void*, void*, void*)>(fn(0x4e7dc0)))(&s->open, s->open_end, heap_node + i);
                else
                    *s->open_end++ = heap_node[i];
        }

        // arg: the original function's parameters
        U solve(Finder* s, U* arg, const BYTE* timer, bool timed, PNode** result)
        {
            const Tiles* t = reinterpret_cast<Tiles*>(arg[2]);
            U goal = arg[3];
            const Params& p = *reinterpret_cast<Params*>(arg[6]);
            if (p.x0 < 0 || p.y0 < 0 || p.x1 > 32768 || p.y1 > 32768 || static_cast<U>(p.depth) > 3)
                return ORIGINAL;
            const int cell_count = at<int>(0xc21310 + p.depth * 8), move_count = at<int>(0xc21314 + p.depth * 8);
            const int* off = &at<int>(0xc21330);
            const Move* moves = &at<Move>(0xc21670);
            const int *turn_cost = &at<int>(0xc215b8), *run_cost = &at<int>(0xc21bf0);
            int(__cdecl * game_rand)() = at<int(__cdecl*)()>(0x9d4798);
            Search search_in = {&p, t, p.avoid};
            const U wheel = at<BYTE>(0xa5a856 + p.cls * 36) ? 17 : 0;
            Pool* pool = s->pool;
            U first_idx = pool->idx;
            BYTE* first_cur = pool->cur;
            int step[81], reach = 0;
            for (int i = 0; i < cell_count; i++)
            {
                step[i] = off[i * 2] * 32 + off[i * 2 + 1];
                reach = max(reach, max(abs(off[i * 2]), abs(off[i * 2 + 1])));
            }
            clear();
            bool ok = reserve(static_cast<U>(s->open_end - s->open));
            if (ok)
                for (PNode** q = s->open; q != s->open_end; q++)
                    heap_node[heap_n] = *q, heap_f[heap_n++] = (*q)->f;
            if (s->hash->size)
                for (HNode* h = s->hash->head->next; h != s->hash->head && ok; h = h->next)
                {
                    Cell* c = cell(h->key >> 15, h->key & 0x7fff);
                    if (c)
                        c->n = h->n;
                    else
                        ok = false;
                }
            if (!ok)
            {
                clear();
                return ORIGINAL;
            }
            U how = NONE;
            Cell* near_cells[81];
            int cost[81];

            struct
            {
                int g;
                Cell* c;
                U id;
                WORD dir;
            } out[32];

            while (heap_n)
            {
                PNode* n = heap_node[0];
                U id = n->id;
                int x = id >> 15, y = id & 0x7fff;
                // neighbours first: if there is no memory for them, nothing has changed yet and the original can go on from here
                {
                    U a = (x + 8) & 31, b = (y + 8) & 31;
                    Cell* c;
                    if (a >= static_cast<U>(reach) && a < 32u - reach && b >= static_cast<U>(reach) && b < 32u - reach)
                    {
                        if (!(c = cell(x, y)))
                        {
                            how = ORIGINAL;
                            break;
                        }
                        for (int i = 1; i < cell_count; i++)
                            near_cells[i] = c + step[i];
                    }
                    else
                    {
                        for (int i = 1; i < cell_count && ok; i++)
                            ok = (near_cells[i] = cell(x + off[i * 2], y + off[i * 2 + 1])) != nullptr;
                        if (!ok)
                        {
                            how = ORIGINAL;
                            break;
                        }
                    }
                }
                if (!reserve(32))
                {
                    how = ORIGINAL;
                    break;
                }
                pop();
                if (id == goal)
                {
                    *result = n;
                    how = FOUND;
                    break;
                }
                opened++;
                U from = n->parent ? n->parent->id : id;
                for (int i = 1; i < cell_count; i++)
                {
                    int c = near_cells[i]->cost;
                    if (c == UNKNOWN)
                        tiles++, near_cells[i]->cost = c = price(search_in, x + off[i * 2], y + off[i * 2 + 1]);
                    cost[i] = c;
                }
                const U dir = n->dir, mode = (dir & 0x80) ? (dir & 0x40 | 0x80) >> 6 : dir >> 6 & 1;
                const int head = dir & 0x3f, run = min(dir >> 8, 0xf0u);
                int out_count = 0;
                for (const Move *m = moves, *moves_end = moves + move_count; m < moves_end; m++)
                {
                    int c = cost[m->cell];
                    if (c == BLOCK)
                        continue;
                    U to = static_cast<U>(x + off[m->cell * 2]) << 15 | static_cast<U>(y + off[m->cell * 2 + 1]);
                    if (to == from)
                        continue;
                    for (int j = 0; j < 8 && m->cross[j]; j++)
                    {
                        int a = cost[m->cross[j]];
                        if (a == BLOCK)
                        {
                            c = BLOCK;
                            break;
                        }
                        if (a > c)
                            c = a;
                    }
                    if (c >= BLOCK)
                        continue;
                    int h = m->heading, g = m->len * c, run_len = m->len / 5;
                    U new_mode = mode;
                    if (to == p.goal2 && p.heading >= 0)
                    {
                        int d = abs(h - p.heading);
                        if (d > 16)
                            d = 32 - d;
                        g += turn_cost[static_cast<int>(wheel) + d] * 0x8ca;
                    }
                    if (mode == 3)
                        run_len += run;
                    else
                    {
                        int d = h - head;
                        new_mode = d <= -16 || (d >= 0 && d <= 16);
                        int a = abs(d);
                        if (!a)
                        {
                            new_mode = mode;
                            run_len += run;
                        }
                        else
                        {
                            if (a > 16)
                                a = 32 - a;
                            g += turn_cost[static_cast<int>(wheel) + a] * 0x4b;
                            U r = new_mode == mode ? run + 4 : run;
                            if (r < 9)
                                g += run_cost[r] * 0x4b;
                            run_len = run_len - 1 > 0 ? run_len - 1 : 0;
                        }
                    }
                    if (p.jitter)
                        g += game_rand() % (p.jitter + 1);
                    out[out_count].g = g;
                    out[out_count].c = near_cells[m->cell];
                    out[out_count].id = to;
                    out[out_count++].dir = static_cast<WORD>((h & 0x3f) | run_len << 8 |
                                                             (new_mode > 1 ? new_mode == 2 ? 0x80 : 0xc0
                                                              : new_mode   ? 0x40
                                                                           : 0));
                }
                while (out_count--)
                {
                    U to = out[out_count].id;
                    PNode* q = out[out_count].c->n;
                    int g = out[out_count].g + n->g;
                    if (!q)
                    {
                        q = new_node(pool);
                        memset(q, 0, sizeof *q);
                        q->id = to;
                        out[out_count].c->n = q;
                    }
                    else if (q->state && g >= q->g)
                        continue;
                    int f = g;
                    q->parent = n;
                    q->g = g;
                    q->dir = out[out_count].dir;
                    if (to != goal)
                    {
                        int dx = abs(static_cast<int>(to >> 15) - static_cast<int>(goal >> 15)),
                            dy = abs(static_cast<int>(to & 0x7fff) - static_cast<int>(goal & 0x7fff));
                        f += (min(dx, dy) * 7 + abs(dx - dy) * 5) * p.weight;
                    }
                    q->f = f;
                    if (q->state == 1)
                    {
                        U i = find(q);
                        if (i < heap_n)
                            sift_up(i, q, f);
                    }
                    else
                    {
                        q->state = 1;
                        sift_up(heap_n++, q, f);
                    }
                }
                n->state = 2;
                if (timed && elapsed() >= *reinterpret_cast<const U*>(timer + 12))
                {
                    how = PAUSE;
                    break;
                }
            }
            if ((how == PAUSE || how == ORIGINAL) && !keep)
                hand_back(s, first_idx, first_cur);
            clear();
            return how;
        }
    };

    static Grid grid;
    // SHADOW's own nodes
    static Pool shadow_pool;
    static void *p_go, *p_pause, *p_found, *p_none;
    static PNode* p_node;
    // SHADOW: ours searches first, on copies of its own, then the original runs and the answers are compared.
    // Searches with random numbers and those that go on after a pause are left out.
    static U want, wpath[4096], wlen, wcount; // want: 0 = nothing to compare; wcount: index in cn.cmp

    static U search(Finder* s, U* arg, const BYTE* timer, bool timed, PNode** result)
    {
        const U64 began = __rdtsc();
        grid.opened = grid.tiles = 0;
        U how = grid.solve(s, arg, timer, timed, result);
        cn.path++;
        cn.opened += grid.opened;
        cn.tiles += grid.tiles;
        if (how == PAUSE)
            cn.paused++;
        else if (how == FOUND)
            cn.found++;
        else if (how == NONE)
            cn.none++;
        else
            cn.handed++;
        cn.cycles += __rdtsc() - began;
        return how;
    }

    static U copy_path(PNode* n, U* w)
    {
        U k = 0;
        for (; n && k + 3 <= 4096; n = n->parent)
        {
            w[k++] = n->id;
            w[k++] = n->g;
            w[k++] = n->dir;
        }
        return k;
    }

    // f: a copy of a fresh finder with only its start node, in a pool of our own
    static void copy_finder(Pool& pool, Finder* s, Finder& f, PNode** open)
    {
        Pool* q = s->pool;
        pool.size = q->size;
        pool.words = q->words;
        pool.bytes = q->bytes;
        if (pool.blocks == pool.blocks_end)
        {
            BYTE* c = (static_cast<BYTE*(__cdecl*)(U)>(fn(0x959a91)))(pool.words * 8);
            (static_cast<void(__thiscall*)(void*, void*, void*)>(fn(0x4e7dc0)))(&pool.blocks, pool.blocks_end, &c);
        }
        pool.idx = 0;
        pool.cur = pool.blocks[0];
        pool.end = pool.cur + pool.bytes;
        PNode* st = new_node(&pool);
        *open = st;
        *st = **s->open;
        f = *s;
        f.pool = &pool;
        f.open = open;
        f.open_end = f.open_cap = open + 1;
    }

    static U __cdecl path_entry(U* arg, BYTE* frame)
    {
        Finder* s = *reinterpret_cast<Finder**>(frame - 0x3fc);
        const BYTE* timer = frame - 0x490;
        U* lim = reinterpret_cast<U*>(arg[12]);
        want = 0;
        if (!shadow)
            return search(s, arg, timer, *lim && timer[1] && *reinterpret_cast<const U*>(timer + 4), &p_node);
        if (s->hash->size || reinterpret_cast<Params*>(arg[6])->jitter || s->open_end - s->open != 1)
            return ORIGINAL;
        PNode *open[1], *r = nullptr;
        Finder f;
        copy_finder(shadow_pool, s, f, open);
        wcount = 0;
        grid.keep = true;
        want = search(&f, arg, timer, false, &r);
        grid.keep = false;
        wlen = want == FOUND ? copy_path(r, wpath) : 0;
        return ORIGINAL;
    }

    // compares how the original ended with our answer
    static void __cdecl path_end(U how, PNode* n)
    {
        static U w[4096];
        if (!want)
            return;
        cn.cmp[wcount]++;
        if (how != want || (how == FOUND && (copy_path(n, w) != wlen || memcmp(w, wpath, wlen * 4))))
            cn.bad[wcount]++;
        want = 0;
    }

    // eax = node
    static __declspec(naked) void h_found()
    {
        __asm
        {
            push eax
            push 2
            call path_end
            add esp, 4
            pop eax
            mov ecx, [ebp - 44ch]
            jmp p_found
        }
    }

    static __declspec(naked) void h_none()
    {
        __asm
        {
            push 0
            push 3
            call path_end
            add esp, 8
            mov ecx, [ebp - 3fch]
            jmp p_none
        }
    }

    // in: edi = the finder's open list, ebx, ebp = the function's frame
    static __declspec(naked) void h_path()
    {
        __asm
        {
            mov eax, fs:[24h]
            cmp eax, tid
            jne go
            push ebp
            push ebx
            call path_entry
            add esp, 8
            cmp eax, 1
            je paused
            cmp eax, 2
            je found
            cmp eax, 3
            je none
        go:
            mov edx, exe
            mov edx, [edx + 5d4798h]
            mov eax, [edi]
            mov ecx, [edi + 4]
            jmp p_go
        paused:
            mov esi, [ebp - 414h]
            jmp p_pause
        found:
            mov eax, p_node
            mov [ebp - 418h], eax
            jmp p_found
        none:
            jmp p_none
        }
    }

    // ROUTE. The same kind of search over 8 m squares, along the links stored in each. The nodes are found by square,
    // and what depends only on the square (avoided, estimated way to the goal) is worked out once.
    // known: 1 avoid looked up, 2 it is in the set, 4 h is there, 8 in use
    struct Spot
    {
        PNode* n;
        int h;
        U known;
    };

    static Spot* squares;
    // squares_used: the entries of squares in use; routestop: a search is given back after that many squares
    static U *squares_used, square_count, square_cap, routestop = ~0u;

    static __forceinline Spot* use_square(U id)
    {
        Spot* p = squares + id;
        if (!p->n && !p->known)
            squares_used[square_count++] = id, p->known = 8;
        return p;
    }

    static void route_clear()
    {
        while (square_count)
            memset(squares + squares_used[--square_count], 0, sizeof(Spot));
        grid.heap_n = 0;
    }

    static __forceinline bool in_big(const BYTE* a)
    {
        return *reinterpret_cast<const int*>(a + 0x16c) >= 0 && *reinterpret_cast<const int*>(a + 0x10) != 0x11;
    }

    static __forceinline U deck(const BYTE* a)
    {
        return *reinterpret_cast<const int*>(a + 0x10) == 0x11 && *reinterpret_cast<const U*>(a + 0x16c)
                   ? *reinterpret_cast<const U*>(a) - *reinterpret_cast<U*>(*reinterpret_cast<BYTE* const*>(a + 0x16c) + 0x168)
                   : 0;
    }

    // estimated way from a to b, as in 0x500f80-0x5010f0
    static int route_left(const BYTE* a, const BYTE* b)
    {
        int e;
        if (in_big(a) || in_big(b))
        {
            U dy = *reinterpret_cast<const U*>(a + 12) - *reinterpret_cast<const U*>(b + 12),
              dx = *reinterpret_cast<const U*>(a + 8) - *reinterpret_cast<const U*>(b + 8);
            __m128d q = _mm_cvtss_sd(_mm_setzero_pd(), _mm_cvtsi32_ss(_mm_setzero_ps(), static_cast<int>(dy * dy + dx * dx)));
            e = _mm_cvttss_si32(_mm_mul_ss(_mm_cvtsd_ss(_mm_setzero_ps(), _mm_sqrt_sd(q, q)), _mm_set_ss(.46875f)));
        }
        else
        {
            int dx = abs(*reinterpret_cast<const WORD*>(a + 4) - *reinterpret_cast<const WORD*>(b + 4)),
                dy = abs(*reinterpret_cast<const WORD*>(a + 6) - *reinterpret_cast<const WORD*>(b + 6));
            e = static_cast<int>((min(dx, dy) * 7 + abs(dx - dy) * 5) * .75);
        }
        return static_cast<int>(static_cast<U>(e) + static_cast<U>(abs(static_cast<int>(deck(a) - deck(b)))) * 4);
    }

    static U route(Finder* s, U* arg, const BYTE* timer, bool timed, PNode** result)
    {
        Grid& g = grid;
        const BYTE* all = *reinterpret_cast<BYTE**>(arg[2]);
        const U count = static_cast<U>(*reinterpret_cast<BYTE**>(arg[2] + 4) - all) / 0x170, goal = arg[3],
                *p = reinterpret_cast<U*>(arg[6]), kind = p[0];
        const Set* avoid = reinterpret_cast<Set*>(p[4]);
        const float jitter = *reinterpret_cast<const float*>(&p[5]);
        if (goal >= count || kind > 11)
            return ORIGINAL;
        if (count > square_cap)
        {
            free(squares);
            free(squares_used);
            squares = static_cast<Spot*>(calloc(count, sizeof(Spot)));
            squares_used = static_cast<U*>(malloc(count * 4));
            square_cap = squares && squares_used ? count : 0;
            if (!square_cap)
            {
                free(squares);
                free(squares_used);
                squares = nullptr;
                squares_used = nullptr;
                return ORIGINAL;
            }
        }
        int(__cdecl * game_rand)() = at<int(__cdecl*)()>(0x9d4798);
        Pool* pool = s->pool;
        U first_idx = pool->idx;
        BYTE* first_cur = pool->cur;
        route_clear();
        bool ok = g.reserve(static_cast<U>(s->open_end - s->open));
        if (ok)
            for (PNode** q = s->open; q != s->open_end; q++)
                g.heap_node[g.heap_n] = *q, g.heap_f[g.heap_n++] = (*q)->f;
        if (ok && s->hash->size)
            for (HNode* h = s->hash->head->next; h != s->hash->head; h = h->next)
            {
                if (h->key >= count)
                {
                    ok = false;
                    break;
                }
                use_square(h->key)->n = h->n;
            }
        if (!ok)
        {
            route_clear();
            return ORIGINAL;
        }
        U how = NONE, left = routestop;
        while (g.heap_n)
        {
            PNode* n = g.heap_node[0];
            const U id = n->id;
            if (id == goal)
            {
                *result = n;
                how = FOUND;
                break;
            }
            // nothing has changed yet, so the original can go on from here
            const BYTE *t = all + id * 0x170, *l = t + 0x18;
            const U links = id < count ? t[0x158] : 255;
            ok = links <= 20 && left-- && g.reserve(20);
            for (U i = 0; i < links && ok; i++)
                ok = *reinterpret_cast<const U*>(l + i * 16) < count;
            if (!ok)
            {
                how = ORIGINAL;
                break;
            }
            g.pop();
            cn.routeopened++;
            const U from = n->parent ? n->parent->id : id;

            struct
            {
                U to;
                int c;
            } out[20];

            int out_count = 0;
            for (U i = 0; i < links; i++, l += 16)
            {
                const U to = *reinterpret_cast<const U*>(l);
                int c = l[4 + kind];
                if (to == from || c == 255)
                    continue;
                c *= 16;
                if (static_cast<BYTE>(p[3]))
                    c = c / 10 + 30;
                if (avoid)
                {
                    Spot* q = use_square(to);
                    if (!(q->known & 1))
                        q->known |= has(avoid, to) ? 3 : 1;
                    if (q->known & 2)
                        c += 4;
                }
                if (const BYTE* o = *reinterpret_cast<BYTE* const*>(t + 0x14))
                    if (p[2] && (o[0xb4] || p[1] == *reinterpret_cast<const U*>(o + 0x90)))
                    {
                        const U e = *reinterpret_cast<const U*>(o + 0xb8);
                        c += e == 2 || (e == 1 && p[2] == 1) ? 200 : 10000;
                    }
                if (jitter != 0)
                {
                    auto f =
                        static_cast<float>(static_cast<double>(static_cast<float>(game_rand()) * (jitter * at<float>(0xc37814))) + 1.0);
                    if (!(game_rand() & 1))
                        f = static_cast<float>(1.0 / static_cast<double>(f));
                    c = _mm_cvttss_si32(_mm_set_ss(static_cast<float>(c) * f));
                }
                out[out_count].to = to;
                out[out_count++].c = c;
            }
            while (out_count--)
            {
                const U to = out[out_count].to;
                Spot* sp = use_square(to);
                PNode* q = sp->n;
                const int cost = static_cast<int>(static_cast<U>(out[out_count].c) + static_cast<U>(n->g));
                if (!q)
                {
                    q = new_node(pool);
                    memset(q, 0, sizeof *q);
                    q->id = to;
                    sp->n = q;
                }
                else if (q->state && cost >= q->g)
                    continue;
                int f = cost;
                q->parent = n;
                q->g = cost;
                if (to != goal)
                {
                    if (!(sp->known & 4))
                        sp->h = route_left(all + to * 0x170, all + goal * 0x170), sp->known |= 4;
                    f = static_cast<int>(static_cast<U>(f) + static_cast<U>(sp->h));
                }
                q->f = f;
                if (q->state == 1)
                {
                    U i = g.find(q);
                    if (i < g.heap_n)
                        g.sift_up(i, q, f);
                }
                else
                {
                    q->state = 1;
                    g.sift_up(g.heap_n++, q, f);
                }
            }
            n->state = 2;
            if (timed && elapsed() >= *reinterpret_cast<const U*>(timer + 12))
            {
                how = PAUSE;
                break;
            }
        }
        if ((how == PAUSE || how == ORIGINAL) && !g.keep)
            g.hand_back(s, first_idx, first_cur);
        route_clear();
        return how;
    }

    static void *t_go, *t_pause, *t_found, *t_none;
    static Pool route_pool;

    static U __cdecl route_entry(U* arg, BYTE* frame)
    {
        Finder* s = *reinterpret_cast<Finder**>(frame - 0xc4);
        const BYTE* timer = frame - 0x13c;
        want = 0;
        cn.route++;
        U64 began = __rdtsc();
        U how = ORIGINAL;
        if (!shadow)
        {
            how = route(s, arg, timer, *reinterpret_cast<U*>(arg[12]) && timer[1] && *reinterpret_cast<const U*>(timer + 4), &p_node);
            if (how == ORIGINAL)
                cn.routeback++;
        }
        else if (!s->hash->size && *reinterpret_cast<float*>(arg[6] + 20) == 0 && s->open_end - s->open == 1)
        {
            PNode *open[1], *r = nullptr;
            Finder f;
            copy_finder(route_pool, s, f, open);
            Hash none = *s->hash;
            f.hash = &none;
            wcount = 6;
            grid.keep = true;
            want = route(&f, arg, timer, false, &r);
            grid.keep = false;
            wlen = want == FOUND ? copy_path(r, wpath) : 0;
        }
        cn.routecycles += __rdtsc() - began;
        return how;
    }

    // in: ebx = the parameters, ebp = the function's frame
    static __declspec(naked) void h_route()
    {
        __asm
        {
            mov eax, fs:[24h]
            cmp eax, tid
            jne go
            push ebp
            push ebx
            call route_entry
            add esp, 8
            mov edi, [ebp - 104h]
            cmp eax, 1
            je paused
            cmp eax, 2
            je found
            cmp eax, 3
            je none
        go:
            mov edx, exe
            movsd xmm0, qword ptr [edx + 838858h]
            mov edi, [ebp - 104h]
            mov eax, [edi]
            mov ecx, [edi + 4]
            jmp t_go
        paused:
            mov esi, [ebp - 0dch]
            jmp t_pause
        found:
            mov esi, p_node
            mov [ebp - 0e8h], esi
            xorps xmm2, xmm2
            jmp t_found
        none:
            jmp t_none
        }
    }

    // esi = node
    static __declspec(naked) void h_route_found()
    {
        __asm
        {
            push esi
            push 2
            call path_end
            add esp, 8
            xorps xmm2, xmm2
            mov ecx, [ebp - 0d8h]
            jmp t_found
        }
    }

    // reached after a path was found, too
    static __declspec(naked) void h_route_end()
    {
        __asm
        {
            cmp dword ptr [ebp - 0f4h], 0
            jne go
            push 0
            push 3
            call path_end
            add esp, 8
        go:
            mov ecx, [ebp - 0c4h]
            jmp t_none
        }
    }

    // HOUSE. The original asks every building in turn, and nearly all fail its bounding sphere: dx*dx + dy*dy + dz*dz
    // <= r*r. Rounding never makes a sum of squares smaller than one of its parts, so with dx*dx + dy*dy > r*r a
    // building is always refused and needs neither its height nor the call.
    struct Point
    {
        void* vt;
        float x, y, z;
    };

    using Inside = BYTE(__thiscall*)(BYTE*, U, Point);

    static U house_original(BYTE** b, BYTE** e, Point* p, U flag, void* sphere)
    {
        U last = 0;
        auto in = static_cast<Inside>(fn(0x539cc0));
        Point q = *p;
        q.vt = sphere;
        for (; b != e; b++)
        {
            if (!in(*b, flag, q))
                continue;
            if (!static_cast<BYTE>(flag))
                return reinterpret_cast<U>(*b);
            BYTE r = in(*b, 0, q);
            last = reinterpret_cast<U>(*b);
            if (r)
                return last;
        }
        return last;
    }

    // the buildings' places side by side, four checked at once. Read again after 64 questions or for another list
    enum
    {
        MAX_HOUSES = 8192
    };

    alignas(16) static float house_x[MAX_HOUSES], house_y[MAX_HOUSES], house_rr[MAX_HOUSES];
    static BYTE **house_list, *house_first;
    static U house_n = ~0u, hleft;

    static void house_read(BYTE** b, U n, void* vt)
    {
        for (U i = 0; i < n; i++)
        {
            BYTE* h = b[i];
            if (i + 8 < n)
                _mm_prefetch(reinterpret_cast<char*>(b[i + 8]) + 0x64, _MM_HINT_T0);
            bool k = *reinterpret_cast<void**>(h + 0x5c) == vt;
            float r = *reinterpret_cast<float*>(h + 0x70);
            // another kind is always asked
            house_x[i] = k ? *reinterpret_cast<float*>(h + 0x64) : 0;
            house_y[i] = k ? *reinterpret_cast<float*>(h + 0x68) : 0;
            house_rr[i] = k ? _mm_cvtss_f32(_mm_mul_ss(_mm_set_ss(r), _mm_set_ss(r))) : HUGE_VALF;
        }
        for (U i = n; i & 3; i++)
            house_x[i] = house_y[i] = 0, house_rr[i] = -1;
        house_list = b;
        house_n = n;
        house_first = n ? *b : nullptr;
        hleft = 64;
    }

    static U __cdecl house(BYTE* game, Point* p, U flag)
    {
        BYTE **b = *reinterpret_cast<BYTE***>(game + 0xc6d4), **e = *reinterpret_cast<BYTE***>(game + 0xc6d8);
        U last = 0, n = static_cast<U>(e - b), test = 0;
        void *vt = fn(0xc21c68), *pvt = fn(0xc2127c);
        const auto in = static_cast<Inside>(fn(0x539cc0));
        cn.house++;
        // true: this is the answer
        auto ask = [&](BYTE* h)
        {
            test++;
            Point q = *p;
            q.vt = pvt;
            if (!in(h, flag, q))
                return false;
            last = reinterpret_cast<U>(h);
            return !static_cast<BYTE>(flag) || in(h, 0, q);
        };
        if (n > MAX_HOUSES - 4)
        {
            for (U i = 0; i < n; i++)
                if (ask(b[i]))
                    break;
        }
        else
        {
            if (b != house_list || n != house_n || !hleft || n && *b != house_first)
                house_read(b, n, vt);
            hleft--;
            const __m128 x = _mm_set1_ps(p->x), y = _mm_set1_ps(p->y);
            bool done = false;
            for (U i = 0; i < n && !done; i += 4)
            {
                __m128 dx = _mm_sub_ps(x, _mm_load_ps(house_x + i)), dy = _mm_sub_ps(y, _mm_load_ps(house_y + i));
                int m = _mm_movemask_ps(_mm_cmpge_ps(_mm_load_ps(house_rr + i), _mm_add_ps(_mm_mul_ps(dy, dy), _mm_mul_ps(dx, dx))));
                for (; m && !done; m &= m - 1)
                {
                    unsigned long k;
                    _BitScanForward(&k, m);
                    if (i + k < n)
                        done = ask(b[i + k]);
                }
            }
        }
        cn.houses += n;
        cn.inside += test;
        if (shadow)
        {
            cn.cmp[1]++;
            if (last != house_original(b, e, p, flag, pvt))
            {
                cn.bad[1]++;
                last = house_original(b, e, p, flag, pvt);
            }
        }
        return last;
    }

    static void* h_done;

    // in: edi = point, [esp+1ch] = game, [ebp+0ch] = flag
    static __declspec(naked) void h_house()
    {
        __asm
        {
            mov eax, [esp + 1ch]
            push dword ptr [ebp + 0ch]
            push edi
            push eax
            call house
            add esp, 12
            mov ecx, eax
            jmp h_done
        }
    }

    // LOS. The game's hash table of lines of sight only hashes one end, so all lines to one spot share a chain. The
    // index hashes both. Nodes are only added at 0x61319e and only removed all together, so the index is complete
    // as long as it has as many nodes as the table; if not, it is built again.
    struct LNode
    {
        LNode *next, *prev;
        U lo, hi;
        void* val;
        U pad;
    };

    struct LTab
    {
        U a;
        float load;
        LNode* head;
        U size;
    };

    struct Slot
    {
        U lo, hi;
        LNode* n;
        U gen;
    };

    static Slot* index_slots;
    static U index_cap, index_gen, index_n;
    static LTab* index_of;
    static LNode* index_head;
    using LFind = U*(__thiscall*)(LTab*, U*, U*, U);
    using LAdd = U*(__thiscall*)(LTab*, U*, U*);

    static __forceinline U index_slot(U lo, U hi)
    {
        U h = lo * 2654435761u ^ hi * 2246822519u;
        return (h ^ h >> 15) & (index_cap - 1);
    }

    static void index_add(LNode* n)
    {
        U i = index_slot(n->lo, n->hi);
        while (index_slots[i].gen == index_gen)
            i = (i + 1) & (index_cap - 1);
        Slot s = {n->lo, n->hi, n, index_gen};
        index_slots[i] = s;
        index_n++;
    }

    // makes the index match the table, with room for more nodes
    static bool index_sync(LTab* t, U more)
    {
        if (index_of == t && index_head == t->head && index_n == t->size && (index_n + more) * 2 <= index_cap)
            return true;
        U c = index_cap ? index_cap : 16384;
        while ((t->size + more) * 2 > c)
            c *= 2;
        if (c != index_cap)
        {
            free(index_slots);
            index_slots = static_cast<Slot*>(calloc(c, sizeof(Slot)));
            index_cap = index_slots ? c : 0;
            index_gen = 0;
            index_of = nullptr;
            if (!index_slots)
                return false;
        }
        if (!++index_gen)
        {
            memset(index_slots, 0, index_cap * sizeof(Slot));
            index_gen = 1;
        }
        index_n = 0;
        index_of = t;
        index_head = t->head;
        if (t->size)
            cn.losnew++;
        for (LNode* n = t->head->next; n != t->head; n = n->next)
            index_add(n);
        return index_n == t->size;
    }

    // out[1]: the node or 0. The caller does not read out[0]
    static U* __fastcall los_find(LTab* t, U, U* out, U* key, U hash)
    {
        auto orig = static_cast<LFind>(fn(0x6159d0));
        if (__readfsdword(0x24) != tid || !index_sync(t, 1))
            return orig(t, out, key, hash);
        U lo = key[0], hi = key[1], i = index_slot(lo, hi);
        LNode* n = nullptr;
        for (; index_slots[i].gen == index_gen; i = (i + 1) & (index_cap - 1))
            if (index_slots[i].lo == lo && index_slots[i].hi == hi)
            {
                n = index_slots[i].n;
                break;
            }
        cn.los++;
        cn.loshit += n != nullptr;
        if (shadow)
        {
            orig(t, out, key, hash);
            cn.cmp[2]++;
            cn.bad[2] += reinterpret_cast<LNode*>(out[1]) != n;
            return out;
        }
        out[0] = reinterpret_cast<U>(t->head);
        out[1] = reinterpret_cast<U>(n);
        return out;
    }

    // out[0]: the node, out[1]: 1 if it is new
    static U* __fastcall los_add(LTab* t, U, U* out, U* kv)
    {
        LAdd orig = static_cast<LAdd>(fn(0x615670));
        bool in = __readfsdword(0x24) == tid && index_sync(t, 1);
        orig(t, out, kv);
        if (in && static_cast<BYTE>(out[1]))
            index_add(reinterpret_cast<LNode*>(out[0]));
        return out;
    }

    // POW. float pow(float, float) through the C library's double version, where a power of 1 is exact. Otherwise the
    // last answer for the same two numbers is given again.
    struct PowEntry
    {
        U x, y;
        float r;
        U used;
    };

    static PowEntry pow_cache[4096];
    static void* pow_go;

    // the original from its start
    static __declspec(naked) void pow_original()
    {
        __asm
        {
            push ebp
            mov ebp, esp
            and esp, 0fffffff8h
            jmp pow_go
        }
    }

    using PowF = float(__cdecl*)(U, U);

    static float __cdecl pow_miss(U x, U y)
    {
        cn.powmiss++;
        float r = (reinterpret_cast<PowF>(pow_original))(x, y);
        PowEntry& p = pow_cache[(x * 2654435761u ^ y * 2246822519u) >> 20];
        p.x = x;
        p.y = y;
        p.r = r;
        p.used = 1;
        return r;
    }

    static void __cdecl pow_check(U x, U y, float r)
    {
        float o = (reinterpret_cast<PowF>(pow_original))(x, y);
        cn.cmp[3]++;
        cn.bad[3] += memcmp(&o, &r, 4) != 0;
    }

    static __declspec(naked) void h_pow()
    {
        __asm
        {
            mov eax, fs:[24h]
            cmp eax, tid
            jne pow_original
            mov eax, [esp + 4]
            mov edx, [esp + 8]
            cmp edx, 3f800000h
            jne table
            mov ecx, eax
            and ecx, 7f800000h
            cmp ecx, 7f800000h
            je pow_original
            inc cn.pow1
            fld dword ptr [esp + 4]
            jmp check
        table:
            imul ecx, eax, 9e3779b1h
            imul edx, edx, 85ebca77h
            xor ecx, edx
            shr ecx, 20
            shl ecx, 4
            cmp dword ptr pow_cache[ecx], eax
            jne pow_miss
            mov edx, [esp + 8]
            cmp dword ptr pow_cache[ecx + 4], edx
            jne pow_miss
            cmp dword ptr pow_cache[ecx + 12], 0
            je pow_miss
            inc cn.powhit
            fld dword ptr pow_cache[ecx + 8]
        check:
            cmp shadow, 0
            jne compare
            ret
        compare:
            mov eax, [esp + 4]
            mov edx, [esp + 8]
            sub esp, 4
            fst dword ptr [esp]
            push edx
            push eax
            call pow_check
            add esp, 12
            ret
        }
    }

    // RAY. The line is walked as before (Bresenham), but four points at a time are compared with the ground, in the
    // same single-precision steps. Looking a few points past the one that blocks changes nothing.
    struct Line
    {
        int x, y, d1x, dx, d1y, dy, err, add, limit, ax, ay, n, m, end, count;
        float len;
    };

    // 1: the ground does not block the line
    static U __cdecl ray(BYTE* g, Line* l, float* a)
    {
        const bool clamp = !*reinterpret_cast<U*>(g + 0x1c);
        const int w = *reinterpret_cast<int*>(g + 0xc), h = *reinterpret_cast<int*>(g + 0x10), gw = *reinterpret_cast<int*>(g + 0xa0),
                  gh = *reinterpret_cast<int*>(g + 0xa4);
        const float *heights = *reinterpret_cast<float**>(g + 0x9c), *none = reinterpret_cast<float*>(g + 0xa8);
        // inside these, neither limit does anything
        const U free_w = gw < 0  ? 0
                         : clamp ? static_cast<U>(max(0, min(w, gw)))
                                 : static_cast<U>(gw),
                free_h = gh < 0  ? 0
                         : clamp ? static_cast<U>(max(0, min(h, gh)))
                                 : static_cast<U>(gh);
        int x = l->x, y = l->y, err = l->err, k = l->count, left = k - l->end;
        const int add = l->add, limit = l->limit, d1x = l->d1x, d1y = l->d1y, dx = l->dx, dy = l->dy;
        cn.ray++;
        if (left > 0)
            cn.raystep += left;
        __m128 z1 = _mm_load1_ps(a + 11), dz = _mm_sub_ps(_mm_load1_ps(a + 3), z1), len = _mm_load1_ps(&l->len);
        __m128i counts = _mm_sub_epi32(_mm_set1_epi32(k), _mm_set_epi32(3, 2, 1, 0));
        // first the places of a few points, then their heights; more at a time the longer the line stays clear
        const float* places[36];
        int size = 4;
        while (left > 0)
        {
            int n = min(left, size), i = 0;
            for (; i < n; i++)
            {
                if (static_cast<U>(x) < free_w && static_cast<U>(y) < free_h)
                    places[i] = heights + (y * gw + x);
                else
                {
                    int cx = x, cy = y;
                    if (clamp)
                    {
                        cx = cx < 0 ? 0 : min(cx, w - 1);
                        cy = cy < 0 ? 0 : min(cy, h - 1);
                    }
                    places[i] = cx >= 0 && cx < gw && cy >= 0 && cy < gh ? heights + (cy * gw + cx) : none;
                }
                _mm_prefetch(reinterpret_cast<const char*>(places[i]), _MM_HINT_T0);
                err += add;
                int s = err >= limit ? -1 : 0;
                err -= limit & s;
                x += (d1x & s) + dx;
                y += (d1y & s) + dy;
            }
            // a last group of less than four repeats its last point; the extra ones are masked out below
            places[i] = places[i + 1] = places[i + 2] = places[n - 1];
            left -= n;
            if (size < 32)
                size *= 2;
            for (i = 0; i < n; i += 4)
            {
                __m128 z = _mm_add_ps(_mm_mul_ps(_mm_div_ps(_mm_cvtepi32_ps(counts), len), dz), z1),
                       ground_z = _mm_movelh_ps(_mm_unpacklo_ps(_mm_load_ss(places[i]), _mm_load_ss(places[i + 1])),
                                                _mm_unpacklo_ps(_mm_load_ss(places[i + 2]), _mm_load_ss(places[i + 3])));
                U m = _mm_movemask_ps(_mm_cmple_ps(z, ground_z));
                if (n - i < 4)
                    m &= (1 << (n - i)) - 1;
                if (m)
                    return 0;
                counts = _mm_sub_epi32(counts, _mm_set1_epi32(4));
            }
        }
        return 1;
    }

    static void *r_clear, *r_blocked, *r_back;
    static U r_want;

    static U __cdecl ray_entry(BYTE* g, Line* l, float* a)
    {
        U r = ray(g, l, a);
        r_want = shadow ? r + 1 : 0;
        return shadow ? 2 : r;
    }

    static void __cdecl ray_end(U r)
    {
        if (r_want)
        {
            cn.cmp[4]++;
            cn.bad[4] += r_want != r + 1;
            r_want = 0;
        }
    }

    // in: edi = the ground, [esp+20h] = line, [ebp+8] = the function's argument
    static __declspec(naked) void h_ray()
    {
        __asm
        {
            mov eax, fs:[24h]
            cmp eax, tid
            jne go
            lea eax, [esp + 20h]
            push dword ptr [ebp + 8]
            push eax
            push edi
            call ray_entry
            add esp, 12
            mov ecx, exe
            movss xmm4, [ecx + 83800ch]
            cmp eax, 1
            je clear_
            ja go
            jmp r_blocked
        clear_:
            jmp r_clear
        go:
            movss xmm3, [esp + 5ch]
            jmp r_back
        }
    }

    static void *r_clear2, *r_blocked2;

    // SHADOW: the original's two ways out
    static __declspec(naked) void h_ray_clear()
    {
        __asm
        {
            push 1
            call ray_end
            add esp, 4
            mov ecx, exe
            movss xmm4, [ecx + 83800ch]
            mov ebx, [esp + 0ch]
            mov esi, [esp + 1ch]
            jmp r_clear2
        }
    }

    static __declspec(naked) void h_ray_blocked()
    {
        __asm
        {
            push 0
            call ray_end
            add esp, 4
            xor al, al
            pop edi
            pop esi
            pop ebx
            jmp r_blocked2
        }
    }

    // BOX. The buildings' boxes are mostly not in the cache. This asks for the one eight places ahead.
    static void* b_back;

    // in: esi = place in the list of buildings, [ebp-14h] = game
    static __declspec(naked) void h_box()
    {
        __asm
        {
            mov edx, [ebp - 14h]
            lea ecx, [esi + 20h]
            cmp ecx, [edx + 0c6d8h]
            jae go
            mov ecx, [ecx]
            prefetcht0 [ecx + 32ch]
            prefetcht0 [ecx + 36ch]
            prefetcht0 [ecx + 3ach]
        go:
            mov ecx, [esi]
            lea eax, [ebp - 34h]
            push eax
            jmp b_back
        }
    }

    // LINKS. What it costs ten kinds of movers to get from each 8 m square to the next, worked out ahead in batches
    // for the game's loop. Only there: a search here uses the Finder of the soldiers' paths and would drop a paused
    // one. The original runs the last search again, which leaves the Finder as it would have been.
    struct Mem
    {
        BYTE* b;
        U n;
    };

    // as in 0x4e4780. -1: no memory. searched: the original would have used the Finder
    static int link_cost(Grid& g, Mem& mem, const Tiles* c, const BYTE* a, const BYTE* b, int* out, bool& searched)
    {
        searched = false;
        const int ax = *reinterpret_cast<const int*>(a + 8), ay = *reinterpret_cast<const int*>(a + 12),
                  bx = *reinterpret_cast<const int*>(b + 8), by = *reinterpret_cast<const int*>(b + 12), w = c->w;
        const int *ground = &at<int>(0xa83984), *edge = &at<int>(0xaf0b00), *table = &at<int>(0xe72900);
        // BLOCK for everyone unless someone can stand on both ends
        for (int end = 0; end < 2; end++)
        {
            BYTE* t = c->t + ((end ? by : ay) * w + (end ? bx : ax)) * 12;
            const int *q = ground + t[0] * 0x2a, *e = edge + (*reinterpret_cast<U*>(t + 4) >> 1 & 7) * 14;
            int k = 0;
            while (k < 10 && !(q[k] < 0x270f && e[k] < 0x270f && q[k] + e[k] < 0x270f))
                k++;
            if (k < 10)
                continue;
            for (k = 0; k < 10; k++)
                out[k] = BLOCK;
            return 0;
        }
        const int margin = max(3 - min(abs(ax - bx), abs(ay - by)), 1);
        int done = 0;
        bool again = true;
        memset(out, 0, 40);
        while (again)
        {
            again = false;
            for (int o = 0; o < 10; o++)
            {
                // like: a kind of mover whose answer is taken over if there is one
                const int k = at<int>(0xc212e0 + o * 4), like = at<int>(0xa5a870 + k * 36), most = at<int>(0xa5a858 + k * 36);
                if (out[k])
                    continue;
                int cost = 1;
                bool search = true;
                Line l;
                if (like != 11)
                {
                    int v = out[like];
                    if (v <= 0)
                        continue;
                    if (v != BLOCK)
                        cost = v, search = false;
                }
                if (search && !(static_cast<BYTE(__thiscall*)(Line*, int, int, int, int, U, U)>(fn(0x753b10)))(&l, ax, ay, bx, by, 0, 0))
                    search = false;
                if (search)
                {
                    float f = 1;
                    if (l.ax || l.ay)
                    {
                        float r = l.ax >= l.ay ? static_cast<float>(l.ay) / static_cast<float>(l.ax)
                                               : static_cast<float>(l.ax) / static_cast<float>(l.ay);
                        r *= r;
                        f = static_cast<float>(sqrt(static_cast<double>(r) + 1.0));
                    }
                    f *= 18.f;
                    int x = l.x, y = l.y, err = l.err, n = l.count;
                    for (;;)
                    {
                        if (n-- <= l.end)
                        {
                            search = false;
                            break;
                        }
                        int nx = x, ny = y;
                        err += l.add;
                        if (err >= l.limit)
                            nx += l.d1x, ny += l.d1y, err -= l.limit;
                        nx += l.dx;
                        ny += l.dy;
                        const int next = _mm_cvttss_si32(_mm_set_ss(static_cast<float>(cost) + f));
                        if (x < 0 || x >= w || y < 0 || y >= c->h)
                            break;
                        BYTE* t = c->t + (y * w + x) * 12;
                        if (table[t[0] * 11 + k] >= 0x270f)
                            break;
                        U flags = *reinterpret_cast<U*>(t + 4), e = flags >> 1 & 7;
                        if (k)
                        {
                            int z = flags >> 4 & 7;
                            if ((z == 1 || z == 2) && ground[t[8] * 0x2a + k] < BLOCK)
                                z = 3;
                            if (z && z <= most)
                                break;
                        }
                        int q = ground[t[0] * 0x2a + k], d = edge[e * 14 + k];
                        if (q >= 0x270f || d >= 0x270f || q + d >= 0x270f)
                            break;
                        cost = next;
                        x = nx;
                        y = ny;
                        if (at<int>(0xaf0afc + e * 56) >= 1)
                            break;
                    }
                }
                // as in 0x4e4bde
                if (search)
                {
                    searched = true;
                    Params p;
                    memset(&p, 0, sizeof p);
                    p.x0 = max(min(ax, bx) - margin, 0);
                    p.x1 = min(max(ax, bx) + margin, w - 1);
                    p.y0 = max(min(ay, by) - margin, 0);
                    p.y1 = min(max(ay, by) + margin, c->h - 1);
                    p.heading = -1;
                    p.goal2 = bx << 15 | by;
                    p.cls = k;
                    p.depth = 1;
                    p.limit = most;
                    p.weight = 900;
                    // a tile outside the limits never gets a node
                    U need = (max(p.x1 - p.x0, 0) * max(p.y1 - p.y0, 0) + 4) * sizeof(PNode);
                    if (need > mem.n)
                    {
                        free(mem.b);
                        mem.b = static_cast<BYTE*>(malloc(need));
                        mem.n = mem.b ? need : 0;
                        if (!mem.b)
                            return -1;
                    }
                    Pool pool;
                    memset(&pool, 0, sizeof pool);
                    pool.size = sizeof(PNode);
                    pool.cur = mem.b;
                    pool.end = mem.b + need;
                    pool.blocks = &mem.b;
                    pool.blocks_end = pool.blocks + 1;
                    pool.bytes = need;
                    PNode *start = new_node(&pool), *found = nullptr;
                    memset(start, 0, sizeof *start);
                    start->id = ax << 15 | ay;
                    start->state = 1;
                    start->dir = 0xffff;
                    Hash none;
                    none.size = 0;
                    Finder finder;
                    finder.pool = &pool;
                    finder.hash = &none;
                    finder.open = &start;
                    finder.open_end = finder.open_cap = &start + 1;
                    U arg[16] = {0};
                    arg[2] = reinterpret_cast<U>(c);
                    arg[3] = p.goal2;
                    arg[6] = reinterpret_cast<U>(&p);
                    U how = g.solve(&finder, arg, nullptr, false, &found);
                    if (how == ORIGINAL)
                        return -1;
                    if (how != FOUND)
                    {
                        out[k] = BLOCK;
                        again = true;
                        continue;
                    }
                    cost = found->g;
                }
                done++;
                out[k] = max(cost, 1);
                again = true;
            }
        }
        return done ? done >= 10 ? 2 : 1 : 0;
    }

    struct Link
    {
        const BYTE *a, *b;
        int cost[10], ret;
        bool searched;
    };

    static Link* lk;
    static U link_count, link_cap, *link_index, link_mask;
    static volatile LONG link_next;
    static const Tiles* lkctx;
    static BYTE *lkto1, *lkto2;
    static Grid* lkgrid[16];
    static Mem link_mem[17];
    static U link_csr;
    static void* link_go;
    // lkon: inside the loop; lka, lkb: the last pair that needed a search
    static bool lkon;
    static const BYTE *lka, *lkb;

    static __forceinline U link_hash(const BYTE* a, const BYTE* b)
    {
        U h = reinterpret_cast<U>(a) * 2654435761u ^ reinterpret_cast<U>(b) * 2246822519u;
        return h ^ h >> 15;
    }

    static Link* find_link(const BYTE* a, const BYTE* b)
    {
        if (!link_count)
            return nullptr;
        for (U i = link_hash(a, b) & link_mask; link_index[i]; i = (i + 1) & link_mask)
        {
            Link& l = lk[link_index[i] - 1];
            if (l.a == a && l.b == b)
                return &l;
        }
        return nullptr;
    }

    static void add_link(const BYTE* a, const BYTE* b)
    {
        if (link_count == link_cap || find_link(a, b))
            return;
        U i = link_hash(a, b) & link_mask;
        while (link_index[i])
            i = (i + 1) & link_mask;
        lk[link_count].a = a;
        lk[link_count].b = b;
        link_index[i] = ++link_count;
    }

    // v: number of the thread; 16: the game's own
    static DWORD __stdcall link_worker(void* v)
    {
        int me = reinterpret_cast<int>(v);
        _mm_setcsr(link_csr);
        Grid* g = me == 16 ? &grid : lkgrid[me];
        g->keep = true;
        for (;;)
        {
            U i = static_cast<U>(InterlockedExchangeAdd(&link_next, 16)), e = min(i + 16, link_count);
            if (i >= link_count)
                break;
            for (; i < e; i++)
                lk[i].ret = link_cost(*g, link_mem[me], lkctx, lk[i].a, lk[i].b, lk[i].cost, lk[i].searched);
        }
        g->keep = false;
        return 0;
    }

    enum
    {
        BATCH = 4096,
        SQUARE_SIZE = 0x170
    };

    // works out ahead what the loop will ask for from square t on; returns the square where the batch ends
    static BYTE* __cdecl link_batch(BYTE* ground, BYTE* t, U second)
    {
        BYTE *all = *reinterpret_cast<BYTE**>(ground + 0x117018), *end = *reinterpret_cast<BYTE**>(ground + 0x11701c),
             *to = static_cast<U>(end - t) > BATCH * SQUARE_SIZE ? t + BATCH * SQUARE_SIZE : end;
        if (__readfsdword(0x24) != tid)
            return end;
        if (t == all && !second)
            lka = lkb = nullptr;
        lkon = true;
        link_count = 0;
        lkctx = reinterpret_cast<Tiles*>(ground + 0x117000);
        if (!lk)
        {
            link_cap = BATCH * 8;
            link_mask = BATCH * 32 - 1;
            lk = static_cast<Link*>(malloc(link_cap * sizeof(Link)));
            link_index = static_cast<U*>(malloc((link_mask + 1) * 4));
            if (!lk || !link_index)
            {
                free(lk);
                free(link_index);
                lk = nullptr;
                link_index = nullptr;
                return end;
            }
        }
        memset(link_index, 0, (link_mask + 1) * 4);
        // squares can be parts of a bigger piece of ground
        auto part = [](const BYTE* q)
        {
            return *reinterpret_cast<const int*>(q + 0x16c) >= 0 && *reinterpret_cast<const int*>(q + 0x10) != 0x11;
        };
        auto whole = [&](const BYTE* q)
        {
            return all + *reinterpret_cast<const int*>(q + 0x16c) * SQUARE_SIZE;
        };
        const int w = *reinterpret_cast<int*>(ground + 0x11702c), h = *reinterpret_cast<int*>(ground + 0x117030);
        for (BYTE* q = t; q < to; q += SQUARE_SIZE)
        {
            if (!second)
            {
                if (part(q) && *reinterpret_cast<int*>(q) < *reinterpret_cast<int*>(q + 0x16c))
                    add_link(q, whole(q));
                continue;
            }
            if (part(q) && *reinterpret_cast<int*>(q) > *reinterpret_cast<int*>(q + 0x16c))
                continue;
            for (int d = 3; d >= 0; d--)
            {
                int x = *reinterpret_cast<WORD*>(q + 4) + at<int>(0xa59bf0 + d * 36),
                    y = *reinterpret_cast<WORD*>(q + 6) + at<int>(0xa59bf4 + d * 36);
                if (x < 0 || x >= w || y < 0 || y >= h)
                    continue;
                BYTE* o = all + (w * y + x) * SQUARE_SIZE;
                if (part(q) && part(o))
                {
                    add_link(q, o);
                    add_link(q, whole(o));
                    add_link(whole(q), o);
                    add_link(whole(q), whole(o));
                }
                else if (part(q))
                {
                    add_link(o, q);
                    add_link(o, whole(q));
                }
                else
                {
                    add_link(q, o);
                    if (part(o))
                        add_link(q, whole(o));
                }
            }
        }
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        HANDLE th[16];
        int n = 0, want = static_cast<int>(min(si.dwNumberOfProcessors, 16u)) - 1;
        if (link_count < 256)
            want = 0;
        link_next = 0;
        link_csr = _mm_getcsr();
        for (int i = 0; i < want; i++)
        {
            if (!lkgrid[i] &&
                !(lkgrid[i] = static_cast<Grid*>(VirtualAlloc(nullptr, sizeof(Grid), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE))))
                break;
            if (!(th[n] = CreateThread(nullptr, 0, link_worker, reinterpret_cast<void*>(i), 0, nullptr)))
                break;
            n++;
        }
        link_worker(reinterpret_cast<void*>(16));
        for (int i = 0; i < n; i++)
        {
            WaitForSingleObject(th[i], INFINITE);
            CloseHandle(th[i]);
        }
        cn.linkpairs += link_count;
        cn.linkruns++;
        return to;
    }

    static void __cdecl free_links()
    {
        lkon = false;
        link_count = 0;
        lkto1 = lkto2 = nullptr;
        free(lk);
        free(link_index);
        lk = nullptr;
        link_index = nullptr;
        for (int i = 0; i < 16; i++)
        {
            if (Grid* g = lkgrid[i])
            {
                for (auto c : g->chunk)
                    if (c)
                        VirtualFree(c, 0, MEM_RELEASE);
                free(g->used_pages);
                free(g->heap_node);
                free(g->heap_f);
                VirtualFree(g, 0, MEM_RELEASE);
                lkgrid[i] = nullptr;
            }
            free(link_mem[i].b);
            link_mem[i].b = nullptr;
            link_mem[i].n = 0;
        }
    }

    static __declspec(naked) void link_original()
    {
        __asm
        {
            push ebp
            mov ebp, esp
            and esp, 0fffffff8h
            jmp link_go
        }
    }

    using LinkF = int(__thiscall*)(const Tiles*, const BYTE*, const BYTE*, int*);

    static int __fastcall h_link(const Tiles* c, U, const BYTE* a, const BYTE* b, int* out)
    {
        auto orig = static_cast<LinkF>(static_cast<void*>(link_original));
        if (__readfsdword(0x24) != tid || !lkon || c != lkctx)
            return orig(c, a, b, out);
        int own[10], r;
        bool searched;
        cn.link++;
        Link* l = find_link(a, b);
        if (l && l->ret >= 0)
        {
            cn.linkhit++;
            memcpy(own, l->cost, 40);
            r = l->ret;
            searched = l->searched;
        }
        else
        {
            bool k = grid.keep;
            grid.keep = true;
            r = link_cost(grid, link_mem[16], c, a, b, own, searched);
            grid.keep = k;
        }
        if (r < 0)
        {
            lka = nullptr;
            return orig(c, a, b, out);
        }
        if (searched)
            lka = a, lkb = b;
        if (shadow)
        {
            int o = orig(c, a, b, out);
            cn.cmp[5]++;
            cn.bad[5] += o != r || memcmp(own, out, 40);
            return o;
        }
        memcpy(out, own, 40);
        return r;
    }

    static void __cdecl link_done()
    {
        const BYTE *a = lka, *b = lkb;
        const Tiles* c = lkctx;
        bool on = lkon && __readfsdword(0x24) == tid;
        if (on)
            free_links();
        int o[10];
        if (on && a)
            (static_cast<LinkF>(static_cast<void*>(link_original)))(c, a, b, o);
        lka = nullptr;
    }

    static void *link_first, *link_second, *link_end;

    // in: ebx = the ground, esi = the square the loop has come to
    static __declspec(naked) void h_link1()
    {
        __asm
        {
            cmp esi, [ebx + 117018h]
            je more
            cmp esi, lkto1
            jb go
        more:
            push 0
            push esi
            push ebx
            call link_batch
            add esp, 12
            mov lkto1, eax
        go:
            mov eax, [esi + 16ch]
            jmp link_first
        }
    }

    static __declspec(naked) void h_link2()
    {
        __asm
        {
            cmp esi, [ebx + 117018h]
            je more
            cmp esi, lkto2
            jb go
        more:
            push 1
            push esi
            push ebx
            call link_batch
            add esp, 12
            mov lkto2, eax
        go:
            mov eax, [esi + 16ch]
            jmp link_second
        }
    }

    static __declspec(naked) void h_link3()
    {
        __asm
        {
            call link_done
            mov eax, exe
            mov eax, [eax + 0a7810ch]
            jmp link_end
        }
    }

    // checksums of the code we rely on, as it is on disk
    struct Code
    {
        U site, rva, end, checksum;
    };

    static const Code expected_code[] = {
        {PATH, 0xe64a0, 0xe6521, 0xf7ad4ac8},    {PATH, 0xe6528, 0xe67ed, 0xc7689659},    {PATH, 0xe67f5, 0xe6e46, 0xa776e325},
        {PATH, 0xe6e4b, 0xe7394, 0x73c5116e},    {PATH, 0xe73a0, 0xe7533, 0x11a0f518},    {PATH, 0xe7540, 0xe7593, 0xbc8634d7},
        {PATH, 0xe7960, 0xe79e3, 0xf41c75f7},    {PATH, 0xe7b80, 0xe7c44, 0xae587ef1},    {PATH, 0xe7dc0, 0xe7f16, 0x2e4aa48c},
        {PATH, 0xe7f20, 0xe8359, 0xf679dac1},    {PATH, 0xe4d80, 0xe4e1a, 0xfc358a45},    {PATH, 0x352da0, 0x352e09, 0x3d7b2f1e},
        {PATH, 0x352e10, 0x352fa0, 0x7b2a839e},  {PATH, 0x821310, 0x821c14, 0xd0c445c5},  {HOUSE, 0x3c06c0, 0x3c0a41, 0x46224e12},
        {HOUSE, 0x139cc0, 0x139fe0, 0x50972ccd}, {HOUSE, 0x229df0, 0x229e38, 0xef2c5027}, {HOUSE, 0x821c68, 0x821c88, 0x5d0bdbeb},
        {LOS, 0x2130b0, 0x2130e9, 0x4b35540e},   {LOS, 0x21318a, 0x2131a9, 0x3f8b6bbf},   {LOS, 0x215670, 0x21584a, 0xe6055359},
        {LOS, 0x215850, 0x2159c8, 0x3ad83094},   {LOS, 0x2159d0, 0x215a67, 0xe1ba7543},   {POW, 0x104090, 0x1040c0, 0xde120582},
        {RAY, 0xf4620, 0xf481a, 0x48935aaa},     {RAY, 0x353b10, 0x353c4a, 0xba929f30},   {BOX, 0x3c1500, 0x3c1673, 0xb77d2c8a},
        {LINKS, 0xe4780, 0xe4d73, 0x52377937},   {LINKS, 0xf1fc7, 0xf20f3, 0xf1d43245},   {LINKS, 0xf1a10, 0xf1abe, 0x998e154f},
        {LINKS, 0xe45a0, 0xe4770, 0x384456c3},   {LINKS, 0x353b10, 0x353c4a, 0xba929f30}, {LINKS, 0x8212e0, 0x821308, 0x1b993174},
        {ROUTE, 0x100a50, 0x100b12, 0xbe5e5a8e}, {ROUTE, 0x100b1a, 0x1013aa, 0x764ab4a5}, {ROUTE, 0x1013b0, 0x1014a2, 0x7010a18f},
        {ROUTE, 0x1014a8, 0x1016e4, 0x41cb07f2}, {ROUTE, 0x1016f0, 0x101938, 0xd2fce22e}, {ROUTE, 0xe7b80, 0xe7c44, 0xae587ef1},
        {ROUTE, 0xe7dc0, 0xe7f16, 0x2e4aa48c},   {ROUTE, 0xe7f20, 0xe8359, 0xf679dac1},   {ROUTE, 0xe7960, 0xe79e3, 0xf41c75f7},
        {ROUTE, 0xe7540, 0xe7593, 0xbc8634d7},   {ROUTE, 0xe4570, 0xe459c, 0xc72726a7},   {ROUTE, 0x352da0, 0x352e09, 0x3d7b2f1e},
        {ROUTE, 0x352e10, 0x352fa0, 0x7b2a839e},
    };

    // FNV-1a of exe bytes a to z, with the loader's address changes taken out
    static U checksum(U a, U z)
    {
        static BYTE b[8192];
        U n = z - a, d = reinterpret_cast<U>(exe) - 0x400000, h = 2166136261u;
        if (n > sizeof b)
            return 0;
        memcpy(b, exe + a, n);
        auto& dir = reinterpret_cast<IMAGE_NT_HEADERS32*>(exe + reinterpret_cast<IMAGE_DOS_HEADER*>(exe)->e_lfanew)
                        ->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
        for (BYTE *p = exe + dir.VirtualAddress, *e = p + dir.Size; p < e;)
        {
            auto* r = reinterpret_cast<IMAGE_BASE_RELOCATION*>(p);
            if (r->SizeOfBlock < 8)
                break;
            if (r->VirtualAddress < z && r->VirtualAddress + 4096 > a)
            {
                WORD* w = reinterpret_cast<WORD*>(r + 1);
                for (U i = 0; i < (r->SizeOfBlock - 8) / 2; i++)
                {
                    U v = r->VirtualAddress + (w[i] & 0xfff);
                    if (w[i] >> 12 == 3 && v >= a && v + 4 <= z)
                        *reinterpret_cast<U*>(b + v - a) -= d;
                }
            }
            p += r->SizeOfBlock;
        }
        for (U i = 0; i < n; i++)
            h = (h ^ b[i]) * 16777619u;
        return h;
    }

    // back = null: the site is a call and only gets another target
    struct Site
    {
        U site, rva, size;
        void* to;
        void** back;
        U cont;
        BYTE old[8];
    };

    static Site sites[] = {
        {PATH, 0xe6579, 6, h_path, &p_go, 0xe657f},
        {PATH | SHADOW, 0xe70ee, 6, h_found, &p_found, 0xe70f4},
        {PATH | SHADOW, 0xe713a, 6, h_none, &p_none, 0xe7140},
        {HOUSE, 0x3c0992, 6, h_house, &h_done, 0x3c0a0d},
        {LOS, 0x2130cf, 5, los_find},
        {LOS, 0x21319e, 5, los_add},
        {POW, 0x104090, 6, h_pow, &pow_go, 0x104096},
        {RAY, 0xf46b7, 6, h_ray, &r_back, 0xf46bd},
        {RAY | SHADOW, 0xf47a5, 5, h_ray_blocked, &r_blocked2, 0xf47aa},
        {RAY | SHADOW, 0xf47b0, 8, h_ray_clear, &r_clear2, 0xf47b8},
        {BOX, 0x3c1568, 6, h_box, &b_back, 0x3c156e},
        {LINKS, 0xe4780, 6, h_link, &link_go, 0xe4786},
        {LINKS, 0xf1fe0, 6, h_link1, &link_first, 0xf1fe6},
        {LINKS, 0xf2030, 6, h_link2, &link_second, 0xf2036},
        {LINKS, 0xf20ee, 5, h_link3, &link_end, 0xf20f3},
        {ROUTE, 0x100b12, 8, h_route, &t_go, 0x100b1a},
        {ROUTE | SHADOW, 0x1013aa, 6, h_route_found, &t_found, 0x1013b0},
        {ROUTE | SHADOW, 0x1014a2, 6, h_route_end, &t_none, 0x1014a8},
    };

    static bool write_code(U rva, const BYTE* b, U n)
    {
        DWORD o, o2;
        if (!VirtualProtect(exe + rva, n, PAGE_EXECUTE_READWRITE, &o))
            return false;
        memcpy(exe + rva, b, n);
        VirtualProtect(exe + rva, n, o, &o2);
        FlushInstructionCache(GetCurrentProcess(), exe + rva, n);
        return true;
    }

    static bool uninstall_site(U site)
    {
        bool ok = true;
        for (auto& s : sites)
            if ((s.site & ~SHADOW) == site && s.old[0])
            {
                ok &= write_code(s.rva, s.old, s.size);
                s.old[0] = 0;
            }
        if (ok)
            live &= ~site;
        return ok;
    }

    static bool install_site(U site)
    {
        for (auto& c : expected_code)
            if (c.site == site && checksum(c.rva, c.end) != c.checksum)
                return false;
        if (site == PATH)
        {
            p_pause = exe + 0xe7073;
            p_found = exe + 0xe70ee;
            p_none = exe + 0xe713a;
        }
        if (site == ROUTE)
        {
            t_pause = exe + 0x101343;
            t_found = exe + 0x1013aa;
            t_none = exe + 0x1014a2;
        }
        if (site == RAY)
        {
            r_clear = exe + 0xf47b0;
            r_blocked = exe + 0xf47a5;
        }
        if (site == POW)
            memset(pow_cache, 0, sizeof pow_cache);
        if (site == LOS)
            index_of = nullptr;
        for (auto& s : sites)
        {
            if ((s.site & ~SHADOW) != site || (s.site & SHADOW && !shadow))
                continue;
            memcpy(s.old, exe + s.rva, s.size);
            BYTE b[8];
            memset(b, 0x90, 8);
            b[0] = s.back ? 0xe9 : 0xe8;
            if (s.back)
                *s.back = exe + s.cont;
            *reinterpret_cast<U*>(b + 1) = reinterpret_cast<U>(s.to) - reinterpret_cast<U>(exe + s.rva + 5);
            if (!write_code(s.rva, b, s.size))
            {
                s.old[0] = 0;
                uninstall_site(site);
                return false;
            }
        }
        live |= site;
        return true;
    }

    // true: exactly the sites in mask are now installed. A site whose code is not as expected is left alone
    static bool install(HMODULE h, U mask)
    {
        if (exe && exe != reinterpret_cast<BYTE*>(h) && live)
            return false;
        exe = reinterpret_cast<BYTE*>(h);
        auto* d = reinterpret_cast<IMAGE_DOS_HEADER*>(exe);
        if (d->e_magic != IMAGE_DOS_SIGNATURE)
            return false;
        auto* nt = reinterpret_cast<IMAGE_NT_HEADERS32*>(exe + d->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.SizeOfImage != 0xb2b000)
            return false;
        U new_shadow = mask & SHADOW;
        mask &= ALL;
        tid = GetCurrentThreadId();
        for (U s = 1; s <= ALL; s *= 2)
            if (live & s && (!(mask & s) || new_shadow != shadow))
                uninstall_site(s);
        if (!live)
            shadow = new_shadow;
        else if (new_shadow != shadow)
            return false;
        for (U s = 1; s <= ALL; s *= 2)
            if (mask & ~live & s)
                install_site(s);
        return live == mask;
    }
}

#pragma warning(pop)
