#pragma once
#include "SFHighlands.h"
#include "Core/SFCore.h"

namespace SFVariation
{
inline uint32_t Roll(uint32_t Seed, int X, int Z, unsigned Channel)
{
    unsigned A = Seed ^ (unsigned(X)*0x9e3779b9u) ^ (unsigned(Z)*0x85ebca6bu) ^ (Channel*0xc2b2ae35u);
    A = (A ^ (A >> 16))*0x7feb352du;
    A = (A ^ (A >> 15))*0x846ca68bu;
    return A ^ (A >> 16);
}

// Outward face bits: west, east, north, south. Bridge decks have water underneath.
inline int Outlets(const sf::Battle& Board, int X, int Z)
{
    const auto* T = Board.TileAt(X,Z);
    if (!T || (!T->water && !T->bridge)) return 0;
    return (X==0 ? 1 : 0) | (X==sf::W-1 ? 2 : 0) |
           (Z==0 ? 4 : 0) | (Z==sf::D-1 ? 8 : 0);
}

// Resolve a straight run from its deck neighbours, then opposite landings.
inline bool AcrossX(const sf::Battle& Board, int X, int Z)
{
    auto Score = [&](int DX, int DZ) {
        int Value = 0;
        for (int S : {-1, 1})
        {
            const auto* T = Board.TileAt(X + DX*S, Z + DZ*S);
            if (T && !T->water && !T->blocked)
                Value += T->bridge ? 8 : T->h == Board.tiles[Z][X].h ? 2 : 1;
        }
        return Value;
    };
    return Score(1,0) > Score(0,1);
}

// Dress continuous chapel climbs, whatever direction the approach faces.
// Require three single rises so isolated bumps keep their masonry lip.
inline bool Stair(const sf::Battle& Board, int X, int Z, int DX, int DZ)
{
    auto Clear = [](const sf::Tile* T) { return T && !T->blocked && !T->water && !T->bridge; };
    auto Rise = [&](int D) {
        const auto* High = Board.TileAt(X+D*DX,Z+D*DZ);
        const auto* Low = Board.TileAt(X+(D+1)*DX,Z+(D+1)*DZ);
        return Clear(High) && Clear(Low) && High->h == Low->h+1;
    };
    return Rise(0) && ((Rise(-2) && Rise(-1)) || (Rise(-1) && Rise(1)) || (Rise(1) && Rise(2)));
}

// Each 4x4 painting supplies 16 interiors. Reserve a common, world-aligned
// border for the transitions. One texture shared by all generated tops.
struct Atlas
{
    static_assert(sf::W == sf::D && sf::W % 2 == 0);
    static constexpr int Cell = 64, Width = sf::W * Cell, Height = Width;
    std::vector<uint32_t> Pixels;
    int Pick[sf::D][sf::W]{};

    static int Offset(int X)
    {
        // PaintedTile samples (world / 100 + .5) / board size.
        return (X + (sf::W + 1)*Cell/2) % Width;
    }

    Atlas(const sf::Battle& Board, const int* Kinds, SFHighlands::Region Area, unsigned Seed)
        : Pixels(Width*Height)
    {
        using namespace SFHighlands;
        std::vector<Sheet> Paint;
        Paint.reserve(Water+1);
        for (int K=0; K<=Water; ++K) Paint.emplace_back(K, false, Area);
        for (int Z=0; Z<sf::D; ++Z)
        for (int X=0; X<sf::W; ++X)
        {
            int& Choice = Pick[Z][X];
            Choice = int(Roll(Seed,X,Z,0)%16);
            while ((X && Choice == Pick[Z][X-1]) || (Z && Choice == Pick[Z-1][X]))
                Choice = (Choice + 1)%16;

            const int Kind = Kinds[Z*sf::W+X];
            const auto& Art = Paint[Kind].Pixels;
            // Taper grass into neighbouring sand on level ground. Never
            // carry a land pigment over a drop, a deck or open water.
            auto Beach = [&](int DX, int DZ) {
                const auto* T = Board.TileAt(X+DX,Z+DZ);
                return Kind <= Grass && T && T->h == Board.tiles[Z][X].h
                    && Kinds[(Z+DZ)*sf::W+X+DX] == Sand;
            };
            const bool L=Beach(-1,0), R=Beach(1,0), N=Beach(0,-1), S=Beach(0,1);
            for (int J=0; J<Cell; ++J)
            for (int I=0; I<Cell; ++I)
            {
                const int U=Offset(X*Cell+I), V=Offset(Z*Cell+J);
                const int Base=(V%256)*256 + U%256;
                const int Alt=(Choice/4*Cell+J)*256 + (Choice%4*Cell+I);
                const int Rim=3 + int(Roll(Seed,U/2,V/2,1)%8);
                const bool Inside=I>=Rim && J>=Rim && I<Cell-Rim && J<Cell-Rim;
                const bool Fringe=(L && I<Rim) || (N && J<Rim) || (R && I>=Cell-Rim) || (S && J>=Cell-Rim);
                Pixels[V*Width+U] = Fringe ? Paint[Sand].Pixels[Base] : Art[Inside ? Alt : Base];
            }
        }
    }
    // Sample the continuous underpainting at texel centres, then lay down
    // fine directional marks in 4K space. Each row can be painted independently.
    static constexpr int Detail = 4096;
    void DetailRow(int V, uint32_t* Dest, const int* Kinds, unsigned Seed) const
    {
        // Width / Detail = 3/16. Fixed point keeps the half-texel wrap exact.
        static_assert(Width * 16 == Detail * 3);
        const int Y = (6*V + 3 - 16 + Width*32) % (Width*32);
        const int B = Y/32, Fy = Y%32;
        const int Z = (((6*V+3)/32 + (sf::D-1)*Cell/2) % Width)/Cell;
        for (int U=0; U<Detail; ++U)
        {
            const int X = (6*U + 3 - 16 + Width*32) % (Width*32);
            const int A = X/32, Fx = X%32;
            const int Col = (((6*U+3)/32 + (sf::W-1)*Cell/2) % Width)/Cell;
            const int K = Kinds[Z*sf::W+Col];
            const bool Wet = K == SFHighlands::Water;
            const bool Green = K <= SFHighlands::Grass;
            const int Across = Green ? U+V/2 : V+U/(Wet ? 16 : 4);
            const int Along = Green ? V : U;
            const unsigned Stroke = Roll(Seed,Across/3,Along/(Wet ? 29 : Green ? 13 : 7),31);
            const int Grain = int(Roll(Seed,U,V,32)%7)-3;
            const int Tint = Grain + int(Stroke%13)-6 + ((Stroke>>8)%29==0 ? 13 : 0);
            const int Right = (A+1)%Width, Next = (B+1)%Height;
            const unsigned P = Pixels[B*Width+A], Q = Pixels[B*Width+Right];
            const unsigned R = Pixels[Next*Width+A], S = Pixels[Next*Width+Right];
            unsigned Ink = 0xff000000u;
            for (int Shift=0; Shift<=16; Shift+=8)
            {
                const int Top = int((P>>Shift)&255)*(32-Fx) + int((Q>>Shift)&255)*Fx;
                const int Bottom = int((R>>Shift)&255)*(32-Fx) + int((S>>Shift)&255)*Fx;
                const int Value = ((Top*(32-Fy)+Bottom*Fy+512)>>10) + Tint;
                Ink |= unsigned(Value<0 ? 0 : Value>255 ? 255 : Value)<<Shift;
            }
            Dest[U] = Ink;
        }
    }
};
}
