#pragma once
#include <string>

namespace sf
{
// Keep the actual ability ID. Several unrelated skills share a school and an impact timeline.
struct SpellStyle
{
	const char* id;
	const char* body;
	const char* accent;
	const char* color;
	const char* highlight;
	int points;
	int pattern;
};

inline const SpellStyle* StyleFor(const std::string& id, const std::string& job)
{
	static constexpr SpellStyle styles[] = {
		{"pinshot", "armor", "whoosh", "#86d45a", "#dcff99", 3, 12},
		{"windpiercer", "whoosh", "ice", "#2acfc1", "#bcfff6", 4, 12},
		{"arrowrain", "hit_heavy", "whoosh", "#799aff", "#d8edff", 5, 12},
		{"hawkeye", "hit_heavy", "armor", "#ff8632", "#ffe18e", 6, 12},
		{"downpour", "terrain", "whoosh", "#318cca", "#a3faff", 5, 10},
		{"flashfreeze", "ice", "zap", "#60dcff", "#efffff", 6, 10},
		{"gale", "whoosh", "terrain", "#5acbad", "#caffdd", 7, 10},
		{"stonepillar", "quake", "shield", "#a98a62", "#e6d3ac", 8, 12},
		{"rockfall", "quake", "hit_heavy", "#bd692c", "#edcb82", 8, 10},
		{"landswrath", "terrain", "quake", "#d79548", "#fff3ad", 3, 11},
		{"haste", "buff", "whoosh", "#e8b04a", "#fff0c0", 7, 11},
		{"slow", "void", "shield", "#7f8fb5", "#e8b04a", 8, 11},
		{"wildshot", "whoosh", "terrain", "#d9b45a", "#c8ffd2", 4, 12},
		{"rewind", "buff", "holy", "#e8c86a", "#fff6d8", 7, 7},
		{"gravwell", "void", "quake", "#5a4bb0", "#ffd27a", 7, 12},
		{"downpour_hexer", "terrain", "void", "#40649e", "#b09dff", 4, 11},
		{"flashfreeze_hexer", "ice", "hit_heavy", "#6cb2ec", "#c1b3ff", 6, 11},
		{"shockwave", "quake", "armor", "#ffb35a", "#ffe7ac", 3, 0},
		{"guard", "shield", "armor", "#79dcff", "#ffe7ac", 4, 0},
		{"runeblade", "armor", "zap", "#ffe7ac", "#bc94ff", 5, 0},
		{"leap", "quake", "whoosh", "#ffb35a", "#f6dcac", 6, 0},
		{"bash", "armor", "hit_heavy", "#ffe7ac", "#ff7740", 7, 0},
		{"intercept", "shield", "whoosh", "#79dcff", "#f6dcac", 8, 0},
		{"cleave", "whoosh", "armor", "#f6dcac", "#ffe7ac", 3, 1},
		{"iron", "armor", "shield", "#ffe7ac", "#79dcff", 4, 1},
		{"rush", "whoosh", "hit_heavy", "#f6dcac", "#ff7740", 5, 1},
		{"breakarmor", "armor", "quake", "#ffe7ac", "#ffb35a", 6, 1},
		{"sentinel", "armor", "void", "#ffe7ac", "#ce71ff", 7, 1},
		{"split", "quake", "terrain", "#ffb35a", "#ffae63", 8, 1},
		{"lionheart", "hit_heavy", "holy", "#ff7740", "#ffdf75", 3, 2},
		{"eternal", "shield", "holy", "#79dcff", "#ffdf75", 4, 2},
		{"heavenfall", "quake", "holy", "#ffb35a", "#ffdf75", 5, 2},
		{"wrath", "hit_heavy", "quake", "#ff7740", "#ffb35a", 6, 2},
		{"trinity", "holy", "quake", "#ffdf75", "#ffb35a", 7, 2},
		{"earthbreaker", "quake", "boom", "#ffb35a", "#ff6326", 8, 2},
		{"bastion", "shield", "terrain", "#79dcff", "#ffae63", 3, 3},
		{"prismatic", "armor", "holy", "#ffe7ac", "#ffdf75", 4, 3},
		{"anchorfall", "quake", "void", "#ffb35a", "#ce71ff", 5, 3},
		{"fireball", "boom", "terrain", "#ff6326", "#ffae63", 6, 3},
		{"frost", "ice", "whoosh", "#73edff", "#f6dcac", 7, 3},
		{"chain", "zap", "whoosh", "#bc94ff", "#f6dcac", 8, 3},
		{"cinder", "boom", "hit", "#ff6326", "#ff6633", 3, 4},
		{"rime", "ice", "void", "#73edff", "#ce71ff", 4, 4},
		{"fulgur", "zap", "hit_heavy", "#bc94ff", "#ff7740", 5, 4},
		{"flare", "boom", "whoosh", "#ff6326", "#f6dcac", 6, 4},
		{"whiteout", "ice", "terrain", "#73edff", "#ffae63", 7, 4},
		{"staticarc", "zap", "ice", "#bc94ff", "#73edff", 8, 4},
		{"firewall", "boom", "quake", "#ff6326", "#ffb35a", 3, 5},
		{"detonate", "boom", "hit_heavy", "#ff6326", "#ff7740", 4, 5},
		{"prison", "ice", "armor", "#73edff", "#ffe7ac", 5, 5},
		{"icewall", "ice", "shield", "#73edff", "#79dcff", 6, 5},
		{"beacon", "zap", "holy", "#bc94ff", "#ffdf75", 7, 5},
		{"conduction", "zap", "terrain", "#bc94ff", "#ffae63", 8, 5},
		{"thermal", "boom", "ice", "#ff6326", "#73edff", 3, 6},
		{"tempest", "zap", "quake", "#bc94ff", "#ffb35a", 4, 6},
		{"sunfall", "boom", "holy", "#ff6326", "#ffdf75", 5, 6},
		{"winterhold", "ice", "quake", "#73edff", "#ffb35a", 6, 6},
		{"thundercrown", "zap", "boom", "#bc94ff", "#ff6326", 7, 6},
		{"stormdebt", "zap", "void", "#bc94ff", "#ce71ff", 8, 6},
		{"renewal", "heal", "holy", "#65ffbc", "#ffdf75", 3, 7},
		{"sunlance", "holy", "hit_heavy", "#ffdf75", "#ff7740", 4, 7},
		{"sanctuary", "holy", "shield", "#ffdf75", "#79dcff", 5, 7},
		{"mend", "heal", "buff", "#65ffbc", "#81caff", 6, 7},
		{"purify", "heal", "ice", "#65ffbc", "#73edff", 7, 7},
		{"protect", "shield", "buff", "#79dcff", "#81caff", 8, 7},
		{"shell", "shield", "void", "#79dcff", "#ce71ff", 3, 8},
		{"radiance", "holy", "heal", "#ffdf75", "#65ffbc", 4, 8},
		{"hallow", "buff", "terrain", "#81caff", "#ffae63", 5, 8},
		{"veil", "buff", "shield", "#81caff", "#79dcff", 6, 8},
		{"rebirth", "heal", "void", "#65ffbc", "#ce71ff", 7, 8},
		{"seraph", "heal", "shield", "#65ffbc", "#79dcff", 8, 8},
		{"celestial", "holy", "buff", "#ffdf75", "#81caff", 3, 9},
		{"revelation", "holy", "boom", "#ffdf75", "#ff6326", 4, 9},
		{"daybreak", "heal", "terrain", "#65ffbc", "#ffae63", 5, 9},
		{"judgment", "holy", "zap", "#ffdf75", "#bc94ff", 6, 9},
		{"haven", "buff", "holy", "#81caff", "#ffdf75", 7, 9},
		{"sunthread", "heal", "whoosh", "#65ffbc", "#f6dcac", 8, 9},
		{"voidbolt", "void", "boom", "#ce71ff", "#ff6326", 3, 10},
		{"hex", "void", "armor", "#ce71ff", "#ffe7ac", 4, 10},
		{"trinity_cleric", "holy", "armor", "#fff6b0", "#72ffce", 5, 11},
	};
	const std::string key = job=="hexer" && (id=="downpour" || id=="flashfreeze") ? id+"_hexer" : id=="trinity" && job=="cleric" ? "trinity_cleric" : id;
	for (const auto& s : styles) if (key==s.id) return &s;
	return nullptr;
}
} // namespace sf
