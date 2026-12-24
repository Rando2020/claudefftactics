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
};
}
