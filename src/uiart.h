// Pictures and fonts for the unit list and the menus, put together from the game's own files at the start.
// Later archives win over earlier ones, loose files in the Data folder over all of them, as in the game.
#pragma once
#include <windows.h>
#include <algorithm>
#include <functional>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <utility>
#include <vector>

namespace uiart
{
    using U = unsigned;

    struct Pic // where it is in the atlas
    {
        char n[12];
        WORD x, y, w, h;
    };

    struct Font
    {
        WORD cw, ch; // cell
        BYTE w[224]; // of each letter, from character 32 on
    };

    struct Image // colours as bytes: red, green, blue, how solid. Top row first
    {
        int w = 0, h = 0;
        std::vector<DWORD> dots;

        Image() = default;

        Image(int width, int height, DWORD colour = 0) : w(width), h(height), dots(width * height, colour)
        {
        }

        DWORD& at(int x, int y)
        {
            return dots[y * w + x];
        }

        DWORD at(int x, int y) const
        {
            return dots[y * w + x];
        }

        Image cut(int left, int top, int right, int bottom) const
        {
            Image r(right - left, bottom - top);
            for (int y = 0; y < r.h; y++)
                for (int x = 0; x < r.w; x++)
                    r.at(x, y) = at(left + x, top + y);
            return r;
        }

        void put(const Image& i, int left, int top)
        {
            for (int y = 0; y < i.h; y++)
                for (int x = 0; x < i.w; x++)
                    at(left + x, top + y) = i.at(x, y);
        }

        Image mirrored() const
        {
            Image r(w, h);
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++)
                    r.at(x, y) = at(w - 1 - x, y);
            return r;
        }

        Image quarter(bool left) const // turned
        {
            Image r(h, w);
            for (int y = 0; y < r.h; y++)
                for (int x = 0; x < r.w; x++)
                    r.at(x, y) = left ? at(w - 1 - y, x) : at(y, h - 1 - x);
            return r;
        }
    };

    static std::vector<Pic> pics;
    static Font fonts[3];
    static Image atlas;

    struct Place // of a file: in an archive, or loose
    {
        std::string path;
        U offset = 0, size = 0;
    };

    struct Source
    {
        std::string name; // lower case
        Place place;
    };

    static const char* const FONTS[] = {"font jv 9 bold aa", "font jv 7 aa", "font modern 12 aa"};
    static std::vector<Source> sources;

    static Source* find(const char* name)
    {
        for (Source& s : sources)
            if (!_stricmp(s.name.c_str(), name))
                return &s;
        return nullptr;
    }

    // u32 0, u32 files; for each file u32 offset, u16 length + name, u16 length + folder. A file ends where the next starts
    static void search_archive(const std::string& path)
    {
        FILE* f = fopen(path.c_str(), "rb");
        if (!f)
            return;
        setvbuf(f, nullptr, _IOFBF, 1 << 16);
        U head[2] = {};
        fread(head, 4, 2, f);
        Source* open = nullptr; // its end is still missing
        char name[256];
        for (U i = 0; i < head[1]; i++)
        {
            U offset;
            WORD length, folder;
            if (!fread(&offset, 4, 1, f) || !fread(&length, 2, 1, f) || length >= sizeof name || fread(name, 1, length, f) != length ||
                !fread(&folder, 2, 1, f) || fseek(f, folder, SEEK_CUR))
                break;
            name[length] = 0;
            if (open)
                open->place.size = offset - open->place.offset;
            open = find(name);
            if (open)
                open->place = {path, offset, 0};
        }
        if (open)
        {
            _fseeki64(f, 0, SEEK_END);
            open->place.size = static_cast<U>(_ftelli64(f)) - open->place.offset;
        }
        fclose(f);
    }

    static void search_folder(const std::string& folder, bool top)
    {
        WIN32_FIND_DATAA d;
        HANDLE h = FindFirstFileA((folder + "\\*").c_str(), &d);
        if (h == INVALID_HANDLE_VALUE)
            return;
        std::vector<std::string> folders, archives;
        do
        {
            const std::string path = folder + "\\" + d.cFileName;
            const size_t length = strlen(d.cFileName);
            if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            {
                if (d.cFileName[0] != '.')
                    folders.push_back(path);
            }
            else if (!top)
            {
                if (Source* s = find(d.cFileName))
                    s->place = {path, 0, d.nFileSizeLow};
            }
            else if (length > 4 && !_stricmp(d.cFileName + length - 4, ".brz"))
                archives.push_back(path);
        } while (FindNextFileA(h, &d));
        FindClose(h);
        const auto before = [](const std::string& a, const std::string& b)
        {
            return _stricmp(a.c_str(), b.c_str()) < 0;
        };
        std::sort(archives.begin(), archives.end(), before);
        std::sort(folders.begin(), folders.end(), before);
        for (const std::string& a : archives)
            search_archive(a);
        for (const std::string& f : folders)
            search_folder(f, false);
    }

    // 32-bit pictures carry how solid they are, 24-bit ones use magenta for nothing
    static Image bmp(const char* name)
    {
        const Source* s = find((std::string(name) + ".bmp").c_str());
        std::vector<BYTE> data(s ? s->place.size : 0);
        FILE* f = data.size() > 54 ? fopen(s->place.path.c_str(), "rb") : nullptr;
        if (!f)
            return {};
        const bool all = !_fseeki64(f, s->place.offset, SEEK_SET) && fread(data.data(), 1, data.size(), f) == data.size();
        fclose(f);
        const auto field = [&data](int at)
        {
            return *reinterpret_cast<const int*>(&data[at]);
        };
        const int from = field(10), w = field(18), h = abs(field(22)), bytes = *reinterpret_cast<const WORD*>(&data[28]) / 8;
        const int row = (w * bytes + 3) & ~3;
        if (!all || w <= 0 || w > 4096 || h <= 0 || h > 4096 || from < 0 || bytes != 3 && bytes != 4 ||
            static_cast<size_t>(from) + row * h > data.size())
            return {};
        Image r(w, h);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
            {
                const BYTE* p = &data[from + (field(22) > 0 ? h - 1 - y : y) * row + x * bytes];
                const bool magenta = p[2] > 200 && p[1] < 60 && p[0] > 200;
                r.at(x, y) = p[2] | p[1] << 8 | p[0] << 16 | static_cast<U>(bytes == 4 ? p[3] : magenta ? 0 : 255) << 24;
            }
        return r;
    }

    static int sum(DWORD c)
    {
        return (c & 255) + (c >> 8 & 255) + (c >> 16 & 255);
    }

    // The panel at the bottom of the battle screen: its bare metal, mirrored so that it can be repeated downwards
    static Image metal(const Image& panel)
    {
        const Image strip = panel.cut(24, 8, 280, 28);
        std::vector<double> rows(strip.h), columns(strip.w);
        double all = 0;
        for (int y = 0; y < strip.h; y++)
            for (int x = 0; x < strip.w; x++)
            {
                const double level = sum(strip.at(x, y)) / 3.;
                rows[y] += level / strip.w;
                columns[x] += level / strip.h;
                all += level / (strip.w * strip.h);
            }
        Image r(strip.w, strip.h * 2);
        for (int y = 0; y < strip.h; y++)
            for (int x = 0; x < strip.w; x++)
            {
                const DWORD c = strip.at(x, y);
                const double more = 2 * all - rows[y] - columns[x]; // no gradient, or it would show as stripes
                DWORD to = c & 0xff000000;
                for (int i = 0; i < 24; i += 8)
                    to |= static_cast<DWORD>(min(max((c >> i & 255) + more, 0.), 255.)) << i;
                r.at(x, y) = r.at(x, r.h - 1 - y) = to;
            }
        return r;
    }

    // Its border round nothing. The right side is the left one mirrored: the game's panel goes on there
    static Image edge(const Image& panel)
    {
        const int width = 6, size = 4 * width, half = size / 2, top = 3;
        Image left(half, size), r(size, size);
        left.put(panel.cut(0, top, half, top + half), 0, 0);
        left.put(panel.cut(0, panel.h - half, half, panel.h), 0, half);
        r.put(left, 0, 0);
        r.put(left.mirrored(), half, 0);
        r.put(Image(size - 2 * width, size - 2 * width), width, width);
        return r;
    }

    // The game's drop-down box: corners of 9 pixels, sides that can be stretched
    static Image popup()
    {
        Image r(32, 32, 0xff111111);
        r.put(bmp("popup top").cut(9, 0, 23, 9), 9, 0);
        r.put(bmp("popup bottom").cut(9, 0, 23, 9), 9, 23);
        r.put(bmp("popup left").cut(0, 9, 9, 23), 0, 9);
        r.put(bmp("popup right").cut(0, 9, 9, 23), 23, 9);
        r.put(bmp("popup ul"), 0, 0);
        r.put(bmp("popup ur"), 23, 0);
        r.put(bmp("popup ll"), 0, 23);
        r.put(bmp("popup lr"), 23, 23);
        return r;
    }

    static Image popup_highlight()
    {
        Image r(54, 22);
        r.put(bmp("popup highlight left"), 0, 0);
        r.put(bmp("popup highlight"), 11, 0);
        r.put(bmp("popup highlight right"), 43, 0);
        return r;
    }

    // A white picture of 12 x 12, each pixel from 16 x 16 points, so that the edge is smooth
    static Image shape(const std::function<bool(double, double)>& inside)
    {
        Image r(12, 12);
        for (int y = 0; y < 12; y++)
            for (int x = 0; x < 12; x++)
            {
                int n = 0;
                for (int i = 0; i < 256; i++)
                    n += inside(x - 6 + (i % 16 + .5) / 16, y - 6 + (i / 16 + .5) / 16);
                r.at(x, y) = 0xffffff | static_cast<DWORD>(n * 255 / 256) << 24;
            }
        return r;
    }

    static Image cross(double line)
    {
        return shape(
            [line](double x, double y)
            {
                const double along = max(fabs(x + y), fabs(x - y)), across = min(fabs(x + y), fabs(x - y));
                return along < 6 && across < line * sqrt(.5);
            });
    }

    // White letters on nothing. The game's picture has 16 x 14 cells; magenta fills what a letter leaves of its cell
    static Image letters(const char* name, Font& font)
    {
        Image r = bmp(name);
        font.cw = static_cast<WORD>(r.w / 16);
        font.ch = static_cast<WORD>(r.h / 14);
        for (int i = 0; i < 224; i++)
        {
            int width = 0;
            for (int x = 0; x < font.cw; x++)
            {
                int y = 0;
                while (y < font.ch && r.at(i % 16 * font.cw + x, i / 16 * font.ch + y) >> 24)
                    y++;
                width += y == font.ch;
            }
            font.w[i] = static_cast<BYTE>(width);
        }
        for (DWORD& c : r.dots) // the letters are dark on a light ground
            c = 0xffffff | static_cast<DWORD>(c >> 24 ? (765 - sum(c)) / 3 : 0) << 24;
        return r;
    }

    using Pictures = std::vector<std::pair<const char*, Image>>;

    // in rows, tallest first, with a gap against bleeding
    static void arrange(const Pictures& pictures)
    {
        const int width = 1024;
        std::vector<const std::pair<const char*, Image>*> order;
        for (const auto& p : pictures)
            order.push_back(&p);
        std::stable_sort(order.begin(), order.end(), [](const auto* a, const auto* b) { return a->second.h > b->second.h; });
        int x = 0, y = 0, row = 0;
        for (const auto* p : order)
        {
            const Image& i = p->second;
            if (x + i.w + 2 > width)
            {
                x = 0;
                y += row;
                row = 0;
            }
            Pic to = {"", static_cast<WORD>(x), static_cast<WORD>(y), static_cast<WORD>(i.w), static_cast<WORD>(i.h)};
            strncpy(to.n, p->first, sizeof to.n);
            pics.push_back(to);
            x += i.w + 2;
            row = max(row, i.h + 2);
        }
        int height = 256;
        while (height < y + row)
            height *= 2;
        atlas = Image(width, height);
        for (size_t i = 0; i < order.size(); i++)
            atlas.put(order[i]->second, pics[i].x, pics[i].y);
    }

    static bool make(const char* game)
    {
        static const struct
        {
            const char *name, *file;
        } plain[] = {
            {"tab", "command group selector"}, {"tab-h", "command group selector rollover"}, {"tab-s", "command group selector down"},
            {"form", "icon, formation"},       {"form-dim", "icon, formation dim"},          {"down", "popup arrow white"},
            {"big", "large orange button"},    {"big-h", "large orange button rollover"},    {"big-d", "large orange button down"}};

        static const struct
        {
            const char *up, *down, *file;
        } arrows[] = {{"arr-up", "arr-dn", "roster left arrow"},
                      {"arr-h-up", "arr-h-dn", "roster left arrow rollover"},
                      {"arr-d-up", "arr-d-dn", "roster left arrow down"}};

        static const struct
        {
            const char* file;
            int w, h; // at least
        } cut[] = {{"unit view background", 280, 157},
                   {"popup top", 23, 9},
                   {"popup bottom", 23, 9},
                   {"popup left", 9, 23},
                   {"popup right", 9, 23}};

        static const struct
        {
            const char* file;
            int w, h; // at most
        } put[] = {{"popup ul", 9, 9},
                   {"popup ur", 9, 9},
                   {"popup ll", 9, 9},
                   {"popup lr", 9, 9},
                   {"popup highlight left", 11, 22},
                   {"popup highlight", 32, 22},
                   {"popup highlight right", 11, 22}};

        if (!pics.empty())
            return true;
        sources.clear();
        const auto want = [](const char* name)
        {
            sources.push_back({std::string(name) + ".bmp", {}});
        };
        for (const auto& p : plain)
            want(p.file);
        for (const auto& a : arrows)
            want(a.file);
        for (const auto& c : cut)
            want(c.file);
        for (const auto& p : put)
            want(p.file);
        for (const char* f : FONTS)
            want(f);
        search_folder(std::string(game) + "\\Data", true);
        for (const Source& s : sources)
            if (!s.place.size)
                return false;
        for (const auto& c : cut)
        {
            const Image i = bmp(c.file);
            if (i.w < c.w || i.h < c.h)
                return false;
        }
        for (const auto& p : put)
        {
            const Image i = bmp(p.file);
            if (!i.w || i.w > p.w || i.h > p.h)
                return false;
        }

        Pictures all;
        const Image panel = bmp("unit view background");
        all.emplace_back("metal", metal(panel));
        all.emplace_back("edge", edge(panel));
        all.emplace_back("well", panel.cut(21, 94, 114, 157));
        for (const auto& p : plain)
            all.emplace_back(p.name, bmp(p.file));
        for (const auto& a : arrows)
        {
            const Image arrow = bmp(a.file);
            all.emplace_back(a.up, arrow.quarter(false));
            all.emplace_back(a.down, arrow.quarter(true));
        }
        all.emplace_back("box", popup());
        all.emplace_back("box-hi", popup_highlight());
        all.emplace_back("dot", shape([](double x, double y) { return x * x + y * y < 6.25; }));
        all.emplace_back("cross", cross(1.7));
        all.emplace_back("cross-b", cross(3.4));
        all.emplace_back("white", Image(4, 4, 0xffffffff));
        static const char* const names[] = {"font-title", "font-text", "font-msg"};
        for (int i = 0; i < 3; i++)
            all.emplace_back(names[i], letters(FONTS[i], fonts[i]));
        for (const auto& p : all)
            if (!p.second.w || p.second.w > 1000)
                return false;
        arrange(all);
        sources.clear();
        return true;
    }
}
