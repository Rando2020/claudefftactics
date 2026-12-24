#pragma once

// Periodic gouache stamps. One sheet covers four cells across and four
// cells (or four half-height courses) down. Pixel words are BGRA on Win64.
#include <cstdint>
#include <vector>

namespace SFHighlands
{
enum Surface { Meadow, Grass, Earth, Rock, Stone, Sand, Water };

struct Sheet
{
    static constexpr int Width = 256;
    int Height;
    std::vector<uint32_t> Pixels;
    uint32_t Seed;

    int Roll(int Limit)
    {
        Seed ^= Seed << 13;
        Seed ^= Seed >> 17;
        Seed ^= Seed << 5;
        return int(Seed % unsigned(Limit));
    }

    static uint32_t Tone(uint32_t Ink, int Delta)
    {
        uint32_t Result = 0xff000000u;
        for (int Shift = 0; Shift <= 16; Shift += 8)
        {
            int V = int((Ink >> Shift) & 255) + Delta;
            Result |= unsigned(V < 0 ? 0 : V > 255 ? 255 : V) << Shift;
        }
        return Result;
    }

    void Dab(int X, int Y, int A, int B, uint32_t Ink, int Lean = 0, bool Block = false)
    {
        for (int J = -B; J <= B; ++J)
        {
            int Row = ((Y + J) & (Height - 1)) * Width;
            int Span = Block ? A - (J == B || J == -B) : A - A * J * J / (B * B + 1);
            int Mid = X + Lean * J / B;
            for (int I = -Span; I <= Span; ++I)
                Pixels[Row + ((Mid + I) & (Width - 1))] = Ink | 0xff000000u;
        }
    }

    void Slab(int X, int Y, int A, int B, uint32_t Ink, bool Hewn)
    {
        Dab(X, Y + 1, A + 1, B + 1, Tone(Ink, -40), 0, Hewn);
        Dab(X, Y - 1, A, B, Tone(Ink, 22), 0, Hewn);
        Dab(X, Y, A, B, Ink, 0, Hewn);
        Dab(X + A / 4, Y + B / 2, A / 2, 1, Tone(Ink, -12));
        if (A > 5) Dab(X - A / 3, Y - B / 2, A / 3, 1, Tone(Ink, 10));
    }

    Sheet(int Kind, bool Wall) : Height(Wall ? 128 : 256), Seed(87133u + unsigned(Kind) * 511u + unsigned(Wall))
    {
        constexpr uint32_t Tops[] = {0x668440,0x839244,0xa88459,0x777568,0x99937e,0xd0b57e,0x367983};
        constexpr uint32_t Sides[] = {0x67523d,0x755d42,0x816248,0x605958,0x756b60,0xa17b52,0x34525a};
        const uint32_t Base = Wall ? Sides[Kind] : Tops[Kind];
        Pixels.assign(Width * Height, Tone(Base, 0));
        const bool Masonry = Kind == Stone;
        const bool Turf = !Wall && Kind <= Grass;
        for (int I = 0; I < 1400; ++I)
        {
            int X = Roll(Width), Y = Roll(Height), A = 3 + Roll(12), B = 1 + Roll(Wall ? 3 : 6);
            Dab(X, Y, A, B, Tone(Base, Roll(31) - 15), Turf ? -4 : 1);
        }

        if (Wall && Kind <= Earth)
        {
            // Broken strata and branching roots under the turf.
            for (int I = 0; I < 85; ++I)
            {
                int X = Roll(Width), Y = Roll(Height), Len = 6 + Roll(17);
                Dab(X, Y, Len, 1, Tone(Base, -19), 3);
                Dab(X, Y + 2, Len - 3, 1, Tone(Base, 12), 3);
            }
            for (int I = 0; I < 55; ++I)
            {
                int X = Roll(Width), Y = Roll(Height), A = 2 + Roll(6);
                Slab(X, Y, A, A / 2, Tone(Base, Roll(36) - 5), false);
            }
            if (Kind != Earth)
                for (int I = 0; I < 20; ++I)
                {
                    int X = Roll(Width), Y = Roll(Height);
                    for (int J = 0; J < 12; ++J)
                    {
                        X += Roll(3) - 1;
                        Dab(X, Y + J * 2, J < 5 ? 1 : 0, 1, Tone(Base, -31));
                        if (J == 5) Dab(X + 3, Y + 14, 0, 4, Tone(Base, -29), 3);
                    }
                }
        }
        else if (Masonry || (Wall && Kind == Water))
        {
            int Pitch = Masonry ? 16 : 8;
            for (int Y = 0; Y < Height; Y += Pitch)
                for (int X = 0; X < Width; X += 32)
                {
                    int C = X + ((Y / Pitch) % 2) * 16;
                    int A = Masonry ? 14 : 9 + Roll(7);
                    Slab(C, Y, A, Pitch / 2 - 2, Tone(Base, Roll(35) - 17), true);
                }
        }
        else if (Kind == Rock)
        {
            for (int I = 0; I < 245; ++I)
            {
                int X = Roll(Width), Y = Roll(Height), A = 4 + Roll(Wall ? 16 : 11);
                Slab(X, Y, A, A / 2, Tone(Base, Roll(48) - 18), false);
            }
        }

        for (int I = 0; I < 2200; ++I)
        {
            int X = Roll(Width), Y = Roll(Height);
            uint32_t Local = Pixels[Y * Width + X];
            int A = Roll(3), Shade = Roll(31) - 15;
            Dab(X, Y, Turf ? 0 : A, 1, Tone(Local, Shade), Turf ? -1 : 0);
        }
        if (Turf)
        {
            for (int I = 0; I < 370; ++I)
            {
                int X = Roll(Width), Y = Roll(Height);
                Dab(X, Y, 3, 1, Tone(Base, -23));
                Dab(X - 1, Y - 2, 0, 2, Tone(Base, 20), 1);
                Dab(X + 1, Y - 1, 0, 2, Tone(Base, 32), -2);
                if (Kind == Meadow && I % 9 == 0)
                {
                    Dab(X, Y - 4, 1, 1, I % 2 ? 0xffdf87 : 0xf0e6c7);
                    Dab(X, Y - 4, 0, 1, 0xd49542);
                }
            }
        }
        if (!Wall && (Kind == Earth || Kind == Sand || Kind == Water))
        {
            for (int I = 0; I < 95; ++I)
            {
                int X = Roll(Width), Y = Roll(Height), A = 1 + Roll(3);
                Slab(X, Y, A, 1, Tone(Base, Roll(48) - 22), false);
            }
        }
        if (Kind == Sand || (!Wall && Kind == Water))
        {
            for (int I = 0; I < 115; ++I)
            {
                int X = Roll(Width), Y = Roll(Height), A = 3 + Roll(9);
                Dab(X, Y, A, 1, Tone(Base, Kind == Water ? 33 : 15), -2);
            }
        }
    }
};
}
