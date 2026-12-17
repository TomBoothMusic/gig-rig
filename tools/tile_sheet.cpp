// Draws every sample tile of the footswitch screens into one picture, using the very code the
// Teensy and the app draw with (firmware/shared/SwitchTile.cpp). For looking at a change to the
// tiles without a Teensy or the app:
//
//   g++ -std=c++17 -O2 -o tile_sheet tools/tile_sheet.cpp firmware/shared/SwitchTile.cpp
//   ./tile_sheet sheet.ppm          (then open sheet.ppm, or: python3 -c "from PIL import Image; Image.open('sheet.ppm').save('sheet.png')")
//
// Each row is one sample page (three tiles); a flashing tile is drawn in the first half of its flash.
//
//   ./tile_sheet gear.ppm gear ["Gear names.txt"]
//
// draws every gear picture instead (firmware/shared/GearArt.h, tools/make_gear_art.py), each as an effect
// switch off and on, under the picture's id, or under Tom's own name for it when his names file is given.
#include "../firmware/shared/SwitchTile.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace
{
using namespace gigrig::tile;

void put (std::vector<unsigned char>& image, int w, int left, int top, const std::vector<Colour>& dots)
{
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x)
        {
            const Colour c = dots[(size_t) (y * side + x)];
            unsigned char* o = &image[(size_t) (((top + y) * w + left + x) * 3)];
            o[0] = (unsigned char) (((c >> 11) & 31) * 255 / 31);
            o[1] = (unsigned char) (((c >> 5) & 63) * 255 / 63);
            o[2] = (unsigned char) ((c & 31) * 255 / 31);
        }
}

std::map<std::string, std::string> readNames (const char* path)
{
    std::map<std::string, std::string> names;
    FILE* f = path != nullptr ? std::fopen (path, "rb") : nullptr;
    char line[512];

    while (f != nullptr && std::fgets (line, sizeof line, f) != nullptr)
    {
        std::string s (line);
        s = s.substr (0, s.find ('#'));
        const auto eq = s.find ('=');
        if (eq == std::string::npos) continue;
        auto trim = [] (std::string t) { const auto a = t.find_first_not_of (" \t\r\n"), b = t.find_last_not_of (" \t\r\n");
                                         return a == std::string::npos ? std::string() : t.substr (a, b - a + 1); };
        const auto id = trim (s.substr (0, eq)), name = trim (s.substr (eq + 1, s.find ('|') == std::string::npos ? std::string::npos : s.find ('|') - eq - 1));
        if (! id.empty() && ! name.empty()) names[id] = name;
    }

    if (f != nullptr) std::fclose (f);
    return names;
}

int gearSheet (const char* out, const char* namesFile)
{
    const auto names = readNames (namesFile);
    const int count = numGearPictures(), perRow = 4, gap = 12, cols = perRow * 2;     // each picture off, then on
    const int rows = (count + perRow - 1) / perRow;
    const int w = cols * side + (cols + 1) * gap + (perRow - 1) * gap, h = rows * side + (rows + 1) * gap;
    std::vector<unsigned char> image ((size_t) (w * h * 3), 0x20);
    std::vector<Colour> dots ((size_t) (side * side));
    bool allFit = true;

    for (int i = 0; i < count; ++i)
    {
        const std::string id = gearPictureId (i);
        static const std::map<std::string, std::string> jobs = { { "@tuner", "Tuner" }, { "@tap", "Tap" }, { "@take", "Test take" },
                                                                  { "@ab", "A/B" }, { "@expression", "Toe switch" } };
        std::string name = names.count (id) ? names.at (id) : jobs.count (id) ? jobs.at (id) : id, second;

        if (name.size() > (size_t) maxText)     // two lines at a space, as the app does (SwitchScreens::effectWords)
        {
            auto cut = name.substr (0, (size_t) maxText + 1).rfind (' ');
            if (cut == std::string::npos || cut == 0) cut = (size_t) maxText;
            second = name.substr (cut);
            second = second.substr (second.find_first_not_of (' ')).substr (0, (size_t) maxText);
            name = name.substr (0, cut);
        }

        const Colour chain = colours::electric;

        for (int on = 0; on < 2; ++on)
        {
            const Tile t = effectTile (name.c_str(), second.empty() ? nullptr : second.c_str(), on == 1, lookChainBorder, chain, gearKind (id.c_str()), 0, 0);

            if (! draw (t, false, dots.data()) || ! gearPictureFits (i))
            {
                allFit = false;
                std::printf ("does not fit: %s\n", id.c_str());
            }

            const int col = (i % perRow) * 2 + on;
            put (image, w, gap + col * (side + gap) + (i % perRow) * gap, gap + (i / perRow) * (side + gap), dots);
        }
    }

    if (FILE* f = std::fopen (out, "wb"))
    {
        std::fprintf (f, "P6\n%d %d\n255\n", w, h);
        std::fwrite (image.data(), 1, image.size(), f);
        std::fclose (f);
    }

    return allFit ? 0 : 1;
}
}

int main (int argc, char** argv)
{
    if (argc > 2 && std::strcmp (argv[2], "gear") == 0)
        return gearSheet (argv[1], argc > 3 ? argv[3] : nullptr);

    const int pages = numDemoPages(), gap = 12, cols = demoTilesPerPage;
    const int w = cols * side + (cols + 1) * gap, h = pages * side + (pages + 1) * gap;
    std::vector<unsigned char> image ((size_t) (w * h * 3), 0x20);
    std::vector<Colour> dots ((size_t) (side * side));
    bool allFit = true;

    for (int page = 0; page < pages; ++page)
        for (int p = 0; p < cols; ++p)
        {
            if (! draw (demoTile (page, p), false, dots.data()))
            {
                allFit = false;
                std::printf ("does not fit: page %d (%s), tile %d\n", page, demoPageName (page), p + 1);
            }

            for (int y = 0; y < side; ++y)
                for (int x = 0; x < side; ++x)
                {
                    const Colour c = dots[(size_t) (y * side + x)];
                    unsigned char* o = &image[(size_t) (((gap + page * (side + gap) + y) * w + gap + p * (side + gap) + x) * 3)];
                    o[0] = (unsigned char) (((c >> 11) & 31) * 255 / 31);
                    o[1] = (unsigned char) (((c >> 5) & 63) * 255 / 63);
                    o[2] = (unsigned char) ((c & 31) * 255 / 31);
                }
        }

    if (FILE* f = std::fopen (argc > 1 ? argv[1] : "sheet.ppm", "wb"))
    {
        std::fprintf (f, "P6\n%d %d\n255\n", w, h);
        std::fwrite (image.data(), 1, image.size(), f);
        std::fclose (f);
    }

    return allFit ? 0 : 1;
}
