// While a map loads, the game softens the edges between kinds of ground (0x725620): six passes over a map with
// one byte per point and kind. Here 16 points at once, byte for byte the same result.
#pragma once
#include <windows.h>
#include <emmintrin.h>
#include <stdlib.h>
#include <string.h>

namespace smooth
{
    using U = unsigned;
    static void(__fastcall* r_smooth)(BYTE*, U);

    // ground: +0C width, +10 height, +20 bytes per kind, +2C kinds + 1, +116F48 the map
    static void __fastcall f_smooth(BYTE* ground, U edx)
    {
        int w = *reinterpret_cast<int*>(ground + 12), h = *reinterpret_cast<int*>(ground + 16), size = *reinterpret_cast<int*>(ground + 32),
            kinds = *reinterpret_cast<int*>(ground + 0x2c) - 1;
        BYTE* map = *reinterpret_cast<BYTE**>(ground + 0x116f48);
        if (w < 3 || h < 3 || kinds < 1 || kinds > 100 || w > 8192 || h > 8192 || size < w * h)
        {
            r_smooth(ground, edx);
            return;
        }
        BYTE* result = static_cast<BYTE*>(malloc(kinds * size));
        auto* sum = static_cast<unsigned short*>(malloc(w * 2 + 32));
        if (!result || !sum)
        {
            free(result);
            free(sum);
            r_smooth(ground, edx);
            return;
        }
        memcpy(result, map, kinds * size);
        const __m128i zero = _mm_setzero_si128(), fifth = _mm_set1_epi16(static_cast<short>(0xcccd)), low = _mm_set1_epi16(0xf3),
                      high = _mm_set1_epi16(0xff);
        for (int pass = 0; pass < 6; pass++)
        {
            for (int y = 1; y < h - 1; y++)
            {
                memset(sum, 0, w * 2 + 32);
                for (int kind = 0; kind < kinds; kind++)
                {
                    const BYTE *row = map + kind * size + y * w, *above = row - w, *below = row + w;
                    BYTE* out = result + kind * size + y * w;
                    int x = 1;
                    for (; x + 17 <= w; x += 16)
                    {
                        __m128i v[5] = {_mm_loadu_si128(reinterpret_cast<const __m128i*>(above + x)),
                                        _mm_loadu_si128(reinterpret_cast<const __m128i*>(below + x)),
                                        _mm_loadu_si128(reinterpret_cast<const __m128i*>(row + x - 1)),
                                        _mm_loadu_si128(reinterpret_cast<const __m128i*>(row + x)),
                                        _mm_loadu_si128(reinterpret_cast<const __m128i*>(row + x + 1))},
                                sum_lo = zero, sum_hi = zero;
                        for (auto& q : v)
                        {
                            sum_lo = _mm_add_epi16(sum_lo, _mm_unpacklo_epi8(q, zero));
                            sum_hi = _mm_add_epi16(sum_hi, _mm_unpackhi_epi8(q, zero));
                        }
                        sum_lo = _mm_srli_epi16(_mm_mulhi_epu16(sum_lo, fifth), 2);
                        sum_hi = _mm_srli_epi16(_mm_mulhi_epu16(sum_hi, fifth), 2);
                        _mm_storeu_si128(reinterpret_cast<__m128i*>(out + x), _mm_packus_epi16(sum_lo, sum_hi));
                        _mm_storeu_si128(reinterpret_cast<__m128i*>(sum + x),
                                         _mm_add_epi16(_mm_loadu_si128(reinterpret_cast<__m128i*>(sum + x)), sum_lo));
                        _mm_storeu_si128(reinterpret_cast<__m128i*>(sum + x + 8),
                                         _mm_add_epi16(_mm_loadu_si128(reinterpret_cast<__m128i*>(sum + x + 8)), sum_hi));
                    }
                    for (; x < w - 1; x++)
                        sum[x] += out[x] = (above[x] + below[x] + row[x - 1] + row[x] + row[x + 1]) / 5;
                }
                // what rounding took away goes to the first kind that is there
                for (int x = 1; x < w - 1; x += 8)
                {
                    __m128i s = _mm_loadu_si128(reinterpret_cast<__m128i*>(sum + x));
                    if (!_mm_movemask_epi8(_mm_and_si128(_mm_cmpgt_epi16(s, low), _mm_cmplt_epi16(s, high))))
                        continue;
                    for (int i = x; i < x + 8 && i < w - 1; i++)
                        if (sum[i] >= 0xf4 && sum[i] < 0xff)
                            for (int kind = 0; kind < kinds; kind++)
                                if (BYTE& p = result[kind * size + y * w + i])
                                {
                                    p += 255 - sum[i];
                                    break;
                                }
                }
            }
            memcpy(map, result, kinds * size);
        }
        free(result);
        free(sum);
    }

    // replaces the game's only call of it
    static bool install(HMODULE exe)
    {
        BYTE* base = reinterpret_cast<BYTE*>(exe);
        auto* nt = reinterpret_cast<IMAGE_NT_HEADERS32*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
        if (nt->OptionalHeader.SizeOfImage != 0xb2b000)
            return false;
        if (memcmp(base + 0x3255b4, "\x8b\xce\xe8\x65\x00\x00\x00", 7) ||
            memcmp(base + 0x325620, "\x83\xec\x28\x53\x55\x8b\xe9\x56\x57\x89\x6c\x24\x30\x8b\x75\x2c\x4e\x0f\xaf\x75\x20", 21) ||
            memcmp(base + 0x325715, "\x0f\xb6\x07\x8b\x7c\x24\x18\x03\xd0\xb8\xcd\xcc\xcc\xcc\xf7\xe2", 16))
            return false;
        r_smooth = reinterpret_cast<void(__fastcall*)(BYTE*, U)>(base + 0x325620);
        DWORD o;
        if (!VirtualProtect(base + 0x3255b7, 4, PAGE_EXECUTE_READWRITE, &o))
            return false;
        *reinterpret_cast<U*>(base + 0x3255b7) = reinterpret_cast<U>(f_smooth) - reinterpret_cast<U>(base + 0x3255bb);
        VirtualProtect(base + 0x3255b7, 4, o, &o);
        FlushInstructionCache(GetCurrentProcess(), base + 0x3255b4, 8);
        return true;
    }
}
