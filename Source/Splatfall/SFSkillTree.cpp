#include "SFBattleManager.h"
#include "Core/SFTree.h"

// The Skill Tree screen: a page of its own over Learn. The rules and the table are in Core/SFTree.h.

std::vector<std::string> ASFBattleManager::TreeSkills() const
{
	std::vector<std::string> Out;
	if (!Camp.Allies.IsValidIndex(Camp.Ally)) return Out;
	const auto& U = Battle.units[Camp.Allies[Camp.Ally]];
	for (const auto& Tree : sf::SkillTrees())
		if (std::find(U.spells.begin(),U.spells.end(),Tree.skill)!=U.spells.end() && Battle.SpellLv(U,Tree.skill)>0) Out.push_back(Tree.skill);
	return Out;
}

bool ASFBattleManager::HasTree(const std::string& Id) const
{
	const auto Skills = TreeSkills();
	return std::find(Skills.begin(),Skills.end(),Id)!=Skills.end();
}

void ASFBattleManager::OpenTree(const std::string& Id)
{
	if (State!=ESFState::Learning || !HasTree(Id)) return;
	const auto Grown = sf::TreeOf(Battle.units[Camp.Allies[Camp.Ally]],Id);
	Study.Tree = Id;
	Study.Prompt = false;
	Study.Branch = FMath::Max(0,Grown.live);
	Study.Step = FMath::Clamp(Grown.own[Study.Branch],0,1);
	Sfx(TEXT("menu_confirm"));
}

void ASFBattleManager::TreeMove(int32 Horizontal, int32 Vertical)
{
	if (Study.Prompt) return;
	if (Horizontal) Study.Step = FMath::Clamp(Study.Step+Horizontal,0,1);
	Study.Branch = (Study.Branch+Vertical+3)%3;
	Sfx(TEXT("menu_move"));
}

void ASFBattleManager::TreeSelect(int32 Code, bool bConfirm)
{
	if (Code>=FStudy::Node && Code<FStudy::Node+6)
	{
		if (Study.Prompt) return;
		const int32 Branch = (Code-FStudy::Node)/2, Step = (Code-FStudy::Node)%2;
		if (Study.Branch!=Branch || Study.Step!=Step) Sfx(TEXT("menu_move"));
		Study.Branch = Branch;
		Study.Step = Step;
		return;
	}
	if (!bConfirm) return;
	if (!Study.Prompt)
	{
		const auto Skills = TreeSkills();
		if (Code>=FStudy::TreeTab && Code<FStudy::TreeTab+int32(Skills.size())) { OpenTree(Skills[Code-FStudy::TreeTab]); return; }
		if (Code==FStudy::Cycle || Code==FStudy::Next || Code==FStudy::Prev)
		{
			const int32 Count = int32(Skills.size());
			const int32 At = int32(std::find(Skills.begin(),Skills.end(),Study.Tree)-Skills.begin());
			if (Count>1) OpenTree(Skills[(At+(Code==FStudy::Prev ? Count-1 : 1))%Count]);
			return;
		}
	}
	if (Code!=-1 && Code!=(Study.Prompt ? FStudy::Accept : FStudy::Buy)) return;
	auto& U = Battle.units[Camp.Allies[Camp.Ally]];
	const int32 Own = sf::TreeOf(U,Study.Tree).own[Study.Branch];
	bool Done = false;
	if (Own>Study.Step) Done = sf::UseBranch(U,Study.Tree,Study.Branch);
	else if (Own==Study.Step && U.job.jp>=sf::TreeCost(Battle,U,Study.Tree,Study.Branch))
	{
		if (!Study.Prompt) { Study.Prompt = true; Sfx(TEXT("menu_confirm")); return; }
		Done = sf::GrowTree(Battle,U,Study.Tree,Study.Branch);
	}
	Study.Prompt = false;
	Sfx(Done ? TEXT("menu_confirm") : TEXT("menu_denied"));
	if (!Done) return;
	// Refresh the lessons underneath, then come back to this page.
	const std::string Tree = Study.Tree;
	const int32 Branch = Study.Branch, Step = Study.Step, First = Study.First;
	OpenStudy(Study.Page,Study.Pick);
	Study.First = First;
	Study.Tree = Tree;
	Study.Branch = Branch;
	Study.Step = Step;
}
