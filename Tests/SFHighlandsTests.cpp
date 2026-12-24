#include "../Source/Splatfall/SFHighlands.h"
#include <cassert>
#include <cstdio>
#include <set>

// Build standalone with a C++17 compiler. Pass a directory prefix ending
// in a slash to export the actual runtime sheets as uncompressed TGA.
int main(int argc, char** argv)
{
    const char* keys[] = {"Lush","Grass","Earth","Rock","Stone","Sand","Water"};
    std::set<uint32_t> unique;
    const char* names[] = {"", "Mere_", "Chapel_"};
    for (int area = 0; area < 3; ++area)
    for (int kind = 0; kind <= SFHighlands::Water; ++kind)
    for (bool side : {false, true})
    {
        const auto region = static_cast<SFHighlands::Region>(area);
        SFHighlands::Sheet sheet(kind, side, region);
        assert(sheet.Pixels == SFHighlands::Sheet(kind, side, region).Pixels);
        assert(sheet.Pixels.size() == size_t(256 * (side ? 128 : 256)));
        uint32_t hash = 2166136261u;
        for (auto pixel : sheet.Pixels)
        {
            assert((pixel >> 24) == 255);
            hash = (hash ^ pixel) * 16777619u;
        }
        assert(unique.insert(hash).second);
        if (argc == 2)
        {
            char path[1024];
            std::snprintf(path, sizeof(path), "%sT_%s%s_%s.tga", argv[1], names[area], keys[kind], side ? "Side" : "Top");
            auto out = std::fopen(path, "wb");
            if (!out) return 1;
            unsigned char header[18] = {0,0,2,0,0,0,0,0,0,0,0,0,0,1,0,0,32,40};
            header[14] = static_cast<unsigned char>(sheet.Height & 255);
            header[15] = static_cast<unsigned char>(sheet.Height >> 8);
            if (std::fwrite(header,1,18,out) != 18 ||
                std::fwrite(sheet.Pixels.data(),4,sheet.Pixels.size(),out) != sheet.Pixels.size() ||
                std::fclose(out)) return 2;
        }
    }
    std::puts("42 distinct deterministic opaque terrain sheets passed");
}
