// The driver compresses the same pictures every time a battle loads, which takes long. The finished ones are kept
// in a folder beside the game and used the next time. Included inside namespace rt, render thread only.
static char tex_dir[MAX_PATH];

static struct
{
    U hit, miss, bad;
    u64 cyc;
} tc;

struct TexHead
{
    U magic, format, w, h, levels, size[14];
};

enum
{
    TEXMAGIC = 0x31544341
};

// file name from the picture's contents and how it was asked for
static bool tex_file_name(const U* p, U bytes, int mip, char* o)
{
    __m128i a = _mm_set_epi32(p[2], p[3], p[4], mip), b = _mm_set_epi32(p[6], p[7], bytes, 0x9e3779b9), c = a, d = b;
    const auto* s = reinterpret_cast<const __m128i*>(p[8]);
    U n = bytes / 64;
    for (U i = 0; i < n; i++, s += 4)
    {
        a = draw::step(a, _mm_loadu_si128(s));
        b = draw::step(b, _mm_loadu_si128(s + 1));
        c = draw::step(c, _mm_loadu_si128(s + 2));
        d = draw::step(d, _mm_loadu_si128(s + 3));
    }
    BYTE tail[64] = {};
    memcpy(tail, s, bytes & 63);
    for (int i = 0; i < 4; i++)
        a = draw::step(a, _mm_loadu_si128(reinterpret_cast<__m128i*>(tail) + i));
    a = draw::step(draw::step(draw::step(a, b), c), d);
    for (int i = 0; i < 3; i++)
        a = draw::step(a, b);
    alignas(16) U q[4];
    _mm_store_si128(reinterpret_cast<__m128i*>(q), a);
    return _snprintf(o, MAX_PATH - 1, "%s\\%08x%08x%08x%08x.tex", tex_dir, q[0], q[1], q[2], q[3]) > 0;
}

#define GL(name, ...) reinterpret_cast<void(__stdcall*)(__VA_ARGS__)>(tru[F_##name])

// glTexImage2D through the folder. false: not a picture for it, nothing done
static bool cached_picture(U* p)
{
    U w = p[3], h = p[4];
    if (!*tex_dir || p[2] != 0x84EE || p[0] != GL_TEXTURE_2D || p[1] || p[5] || !p[8] || w * h < 128 * 128 || w > 8192 || h > 8192 ||
        p[6] != GL_RGBA && p[6] != GL_BGRA || p[7] != GL_UNSIGNED_BYTE && p[7] != 0x8367 && p[7] != 0x8035 ||
        !tru[F_glCompressedTexImage2D] || !tru[F_glGetCompressedTexImage])
        return false;
    u64 start = __rdtsc();
    int mip = 0;
    GL(glGetTexParameteriv, U, U, int*)(GL_TEXTURE_2D, 0x8191, &mip);
    char name[MAX_PATH];
    name[MAX_PATH - 1] = 0;
    if (!tex_file_name(p, w * h * 4, mip, name))
        return false;
    HANDLE file = CreateFileA(name, GENERIC_READ | FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file != INVALID_HANDLE_VALUE)
    {
        DWORD file_size = GetFileSize(file, nullptr), got = 0;
        BYTE* data = file_size > sizeof(TexHead) && file_size < 128u << 20 ? static_cast<BYTE*>(malloc(file_size)) : nullptr;
        bool ok = data && ReadFile(file, data, file_size, &got, nullptr) && got == file_size;
        auto* head = reinterpret_cast<TexHead*>(data);
        FILETIME now;
        GetSystemTimeAsFileTime(&now);
        SetFileTime(file, nullptr, nullptr, &now);
        CloseHandle(file);
        if (ok)
        {
            u64 all = sizeof(TexHead);
            ok = head->magic == TEXMAGIC && head->w == w && head->h == h && head->levels && head->levels <= 14;
            for (U i = 0; ok && i < head->levels; i++)
                all += head->size[i];
            ok = ok && all == file_size;
        }
        if (ok)
        {
            if (mip)
                GL(glTexParameteri, U, U, int)(GL_TEXTURE_2D, 0x8191, 0);
            BYTE* level_data = data + sizeof(TexHead);
            for (U i = 0; i < head->levels; level_data += head->size[i++])
                GL(glCompressedTexImage2D, U, int, U, int, int, int, int, const void*)(GL_TEXTURE_2D, i, head->format, max(1u, w >> i),
                                                                                       max(1u, h >> i), 0, head->size[i], level_data);
            if (mip)
                GL(glTexParameteri, U, U, int)(GL_TEXTURE_2D, 0x8191, mip);
            tc.hit++;
            pace_upload(file_size);
        }
        else
            tc.bad++;
        free(data);
        if (ok)
        {
            tc.cyc += __rdtsc() - start;
            return true;
        }
    }
    call(tru[F_glTexImage2D], na[F_glTexImage2D], p);
    tc.miss++;
    TexHead head = {TEXMAGIC, 0, w, h};
    U sum = 0;
    auto level = [](int i, U what)
    {
        int v = 0;
        GL(glGetTexLevelParameteriv, U, int, U, int*)(GL_TEXTURE_2D, i, what, &v);
        return v;
    };
    for (U i = 0; i < 14; i++)
    {
        if (!level(i, 0x86A1))
            break;
        if (!i)
            head.format = level(0, 0x1003);
        head.size[i] = level(i, 0x86A0);
        if (level(i, 0x1000) != max(1u, w >> i) || level(i, 0x1001) != max(1u, h >> i) || !head.size[i] || head.size[i] > 64u << 20)
            break;
        sum += head.size[i];
        head.levels = i + 1;
        if (!mip || w >> i <= 1 && h >> i <= 1)
            break;
    }
    // written under another name first, so half a file is never found
    if (head.levels && head.format && (!mip || w >> (head.levels - 1) <= 1 && h >> (head.levels - 1) <= 1))
        if (BYTE* data = static_cast<BYTE*>(malloc(sum)))
        {
            U o = 0;
            for (U i = 0; i < head.levels; o += head.size[i++])
                GL(glGetCompressedTexImage, U, int, void*)(GL_TEXTURE_2D, i, data + o);
            char tmp[MAX_PATH + 4];
            sprintf(tmp, "%s.new", name);
            HANDLE file = CreateFileA(tmp, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
            if (file != INVALID_HANDLE_VALUE)
            {
                DWORD got = 0, g2 = 0;
                bool ok = WriteFile(file, &head, sizeof head, &got, nullptr) && WriteFile(file, data, sum, &g2, nullptr) &&
                          got == sizeof head && g2 == sum;
                CloseHandle(file);
                if (!ok || !MoveFileExA(tmp, name, MOVEFILE_REPLACE_EXISTING))
                    DeleteFileA(tmp);
            }
            free(data);
        }
    tc.cyc += __rdtsc() - start;
    return true;
}

#undef GL

// over 3 GB: deletes the longest unused files, down to 2 GB, and only those with our kind of name
static DWORD WINAPI clean_tex_dir(void*)
{
    struct Entry
    {
        u64 time;
        U size_kb;
        char name[40];
    };

    char path[MAX_PATH];
    _snprintf(path, MAX_PATH - 1, "%s\\*.tex", tex_dir);
    path[MAX_PATH - 1] = 0;
    WIN32_FIND_DATAA found;
    HANDLE search = FindFirstFileA(path, &found);
    if (search == INVALID_HANDLE_VALUE)
        return 0;
    U count = 0, cap = 1 << 16;
    u64 total_kb = 0;
    Entry* files = static_cast<Entry*>(malloc(cap * sizeof(Entry)));
    if (files)
        do
        {
            if (strlen(found.cFileName) == 36 && count < cap)
            {
                files[count].time = static_cast<u64>(found.ftLastWriteTime.dwHighDateTime) << 32 | found.ftLastWriteTime.dwLowDateTime;
                files[count].size_kb = found.nFileSizeLow / 1024 + 1;
                strcpy(files[count].name, found.cFileName);
                total_kb += files[count++].size_kb;
            }
        } while (FindNextFileA(search, &found));
    FindClose(search);
    if (files && total_kb > 3u << 20)
    {
        qsort(files, count, sizeof(Entry),
              [](const void* a, const void* b)
              {
                  return static_cast<const Entry*>(a)->time < static_cast<const Entry*>(b)->time
                             ? -1
                             : static_cast<const Entry*>(a)->time > static_cast<const Entry*>(b)->time;
              });
        for (U i = 0; i < count && total_kb > 2u << 20; i++)
        {
            _snprintf(path, MAX_PATH - 1, "%s\\%s", tex_dir, files[i].name);
            if (DeleteFileA(path))
                total_kb -= files[i].size_kb;
        }
    }
    free(files);
    return 0;
}

static void texcache(const char* dir)
{
    _snprintf(tex_dir, MAX_PATH - 60, "%s\\anthracite_textures", dir);
    tex_dir[MAX_PATH - 60] = 0;
    CreateDirectoryA(tex_dir, nullptr);
    if (GetFileAttributesA(tex_dir) == INVALID_FILE_ATTRIBUTES)
        *tex_dir = 0;
    else if (HANDLE t = CreateThread(nullptr, 0, clean_tex_dir, nullptr, 0, nullptr))
    {
        SetThreadPriority(t, THREAD_PRIORITY_LOWEST);
        CloseHandle(t);
    }
}
