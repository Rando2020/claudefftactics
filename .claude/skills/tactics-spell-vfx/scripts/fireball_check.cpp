// Standalone FX Lab reference. Link with SFCore.cpp, with Source/Splatfall/Core on the include path.
#include "SFCore.h"
#include <cassert>
#include <iostream>
#include <set>

using namespace sf;

static std::vector<Step> Square(int tx, int tz)
{
    std::vector<Step> cells;
    if (!Battle::InBounds(tx, tz)) return cells;
    for (int z = tz - 1; z <= tz + 1; ++z)
        for (int x = tx - 1; x <= tx + 1; ++x)
            if (Battle::InBounds(x, z)) cells.push_back({x, z});
    return cells;
}

// Run on a scratch copy for the preview and on the isolated lab board at impact.
static std::set<int> ApplyFire(Battle& board, const std::vector<Step>& cells)
{
    std::set<int> burning;
    for (const Step& cell : cells)
    {
        board.Paint(cell.x, cell.z, Field::Fire, 2, 2, Team::Player);
        if (board.FieldAt(cell.x, cell.z) == Field::Fire)
            burning.insert(Battle::Key(cell.x, cell.z));
    }
    return burning;
}

int main()
{
    const auto cells = Square(3, 3);
    assert(cells.size() == 9 && Square(0, 3).size() == 6);
    assert(Square(W-1, D-1).size() == 4 && Square(-1, 0).empty());
    Battle lab{};
    Battle preview = lab;
    const auto predicted = ApplyFire(preview, cells);
    assert(predicted.size() == 9 && lab.FieldAt(3, 3) == Field::None);
    assert(ApplyFire(lab, cells) == predicted);
    assert(lab.AgeFields().empty() && lab.tiles[3][3].fieldTurns == 1);
    assert(ApplyFire(lab, cells) == predicted && lab.tiles[3][3].fieldTurns == 2);
    assert(lab.AgeFields().empty() && lab.AgeFields().size() == 9);
    for (const Step& cell : cells) assert(lab.FieldAt(cell.x, cell.z) == Field::None);
    lab.tiles[2][2].blocked = true;
    lab.tiles[2][3].field = Field::Holy;
    lab.tiles[2][4].field = Field::Ice;
    assert(ApplyFire(lab, cells).size() == 6);
    assert(lab.FieldAt(3, 2) == Field::Holy && lab.FieldAt(4, 2) == Field::None);
    lab.tiles[3][3].water = true;
    lab.tiles[3][3].field = Field::None;
    assert(!ApplyFire(lab, cells).count(Battle::Key(3, 3)));
    std::cout << "Fireball footprint, preview, refresh, expiry and terrain passed\n";
}
