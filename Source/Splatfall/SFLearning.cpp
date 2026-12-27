#include "SFBattleManager.h"

namespace
{
struct FLinkLesson
{
	const char* Id;
	const char* First;
	const char* Second;
};
constexpr FLinkLesson Links[] = {
	{"steam","fireball","frost"}, {"sleet","frost","chain"}, {"plasma","chain","fireball"},
	{"bulwark","shockwave","guard"}, {"aegis","guard","runeblade"}, {"onslaught","runeblade","shockwave"},
	{"grace","renewal","sunlance"}, {"vigil","sunlance","sanctuary"}, {"refuge","sanctuary","renewal"}
};

const char* ClassTitle(const std::string& Cls)
{
	return Cls=="knight" ? "Knight" : Cls=="ranger" ? "Ranger" : Cls=="shaper" ? "Landshaper" : Cls=="cleric" ? "White Mage" : Cls=="chrono" ? "Time Mage" : "Black Mage";
}

FString LessonName(const std::string& Id)
{
	return UTF8_TO_TCHAR(sf::Abilities().at(Id).name.c_str());
}
}

bool ASFBattleManager::CanStudy(const sf::Unit& U) const
{
	auto Affordable = [&](const std::string& Id) {
		const int Cost = Battle.LearnCost(U,Id);
		return Cost > 0 && Cost <= U.job.jp && Battle.Prerequisite(U,Id);
	};
	for (const auto& Id : U.spells) if (Affordable(Id)) return true;
	for (const auto& Link : Links) if (Affordable(Link.Id)) return true;
	for (const auto& Perk : sf::Passives()) if (Affordable(Perk.id)) return true;
	return false;
}

void ASFBattleManager::OpenStudy(int32 Page, int32 Pick)
{
	if (State != ESFState::Roster && State != ESFState::Learning) return;
	if (!Camp.Allies.IsValidIndex(Camp.Ally)) return;
	const int32 StudentIndex = Camp.Allies[Camp.Ally];
	if (StudentIndex < 0 || StudentIndex >= int32(Battle.units.size())) return;
	const auto& U = Battle.units[StudentIndex];
	const int32 KeptTag = Study.Tag;
	Study = FStudy();
	// Resolve future ranks on a copy. Never grant a rank just to preview it.
	auto Student = U;
	for (const auto& Id : U.spells)
	{
		if (sf::Resonance(Id)) continue; // its own page, below
		const int32 Category = sf::Ultimate(Id) ? 4 : 0;
		const int32 Known = Battle.SpellLv(U,Id);
		const int32 Count = int32(sf::Abilities().at(Id).levels.size());
		Student.job.learned[Id] = Count;
		for (int32 Rank=1; Rank<=Count; ++Rank)
		{
			auto& Row = Study.Pages[Category].AddDefaulted_GetRef();
			Row.Id = Id;
			Row.Rank = Rank;
			Row.Owned = Known >= Rank;
			Row.Ability = Battle.AbFor(Student,Id,Rank);
			Row.Title = LessonName(Id);
			if (Count>1) Row.Title += TEXT(" ") + FString::ChrN(Rank,'I');
			Row.Description = UTF8_TO_TCHAR(Row.Ability.desc.c_str());
			if (Id=="fireball" && Rank==2) Row.Description = TEXT("Hits a 3x3 area and inflicts Burn.");
			if (Row.Owned) continue;
			Row.Cost = Rank==3 ? 50 : Rank==2 ? 30 : Battle.LearnCost(U,Id);
			if (Rank > Known+1)
				Row.Requirement = TEXT("Requires ") + LessonName(Id) + TEXT(" ") + FString::ChrN(Rank-1,'I');
			else if (!Battle.Prerequisite(U,Id))
				Row.Requirement = Id=="trinity" ? TEXT("Requires ") + LessonName(U.cls=="knight" ? "prismatic" : "judgment")
					: LessonName(sf::ElementFX(Id)) + TEXT(" III or II with mastery");
		}
		Student.job = U.job;
	}
	for (const auto& Perk : sf::Passives())
	{
		const bool Known = U.job.learned.count(Perk.id)>0;
		const int32 Cost = Battle.LearnCost(U,Perk.id);
		if (!Known && !Cost) continue; // another class teaches it
		auto& Row = Study.Pages[1].AddDefaulted_GetRef();
		Row.Id = Perk.id;
		Row.Passive = true;
		Row.Owned = Known;
		Row.Worn = U.job.passive==Perk.id;
		Row.Cost = Cost;
		Row.Title = UTF8_TO_TCHAR(Perk.name);
		Row.Description = UTF8_TO_TCHAR(Perk.effect);
	}
	for (const auto& Pair : sf::Pairings())
	{
		if (U.cls!=Pair.first && U.cls!=Pair.second) continue;
		const FString First = UTF8_TO_TCHAR(ClassTitle(Pair.first)), Other = UTF8_TO_TCHAR(ClassTitle(Pair.second));
		const bool Worn = Pair.Open(U.cls,U.job.second);
		auto& Row = Study.Pages[2].AddDefaulted_GetRef();
		Row.Id = Pair.id;
		Row.Secret = !Worn || !Pair.built;
		Row.Title = Worn ? UTF8_TO_TCHAR(Pair.name) : TEXT("???");
		Row.Description = Worn ? FString(UTF8_TO_TCHAR(Pair.idea)) : TEXT("A skill for someone who wears both classes at once.");
		if (!Worn) Row.Requirement = First + TEXT(" + ") + Other;
		else if (!Pair.built) Row.Requirement = TEXT("Not made yet");
		if (Row.Secret) continue;
		Student.job.learned[Pair.id] = 1;
		Row.Ability = Battle.AbFor(Student,Pair.id,1);
		Student.job = U.job;
		Row.Description = UTF8_TO_TCHAR(Row.Ability.desc.c_str());
		Row.Owned = Battle.SpellLv(U,Pair.id)>0;
		Row.Cost = Battle.LearnCost(U,Pair.id);
	}
	for (const auto& Link : Links)
	{
		if (std::find(U.spells.begin(),U.spells.end(),Link.First)==U.spells.end()) continue;
		auto& Row = Study.Pages[3].AddDefaulted_GetRef();
		Row.Id = Link.Id;
		Row.Title = UTF8_TO_TCHAR(Link.Id);
		Row.Title[0] = FChar::ToUpper(Row.Title[0]);
		Row.Ability = Battle.AbFor(U,Link.First,1);
		Row.Owned = Battle.SpellLv(U,Link.Id)>0;
		Row.Cost = Battle.LearnCost(U,Link.Id);
		Row.Description = LessonName(Link.First) + TEXT(" II  +  ") + LessonName(Link.Second) + TEXT(" II");
		if (!Battle.Prerequisite(U,Link.Id)) Row.Requirement = TEXT("Requires both ranks above");
	}
	if (Study.Pages[Page].IsEmpty()) Page = 0;
	const auto& Rows = Study.Pages[Page];
	if (Rows.IsEmpty()) return;
	State = ESFState::Learning;
	Study.Page = Page;
	if (Page==0)
	{
		std::vector<std::string> Ids;
		for (const auto& Row : Rows) if (Row.Rank==1) Ids.push_back(Row.Id);
		Study.Tags = UsefulTags(Ids);
	}
	// A lesson asked for by name wins over the filter.
	const bool bKeep = Study.Tags.Contains(KeptTag) && (!Rows.IsValidIndex(Pick) || (sf::SkillTags(Rows[Pick].Id) & KeptTag));
	Study.Tag = bKeep ? KeptTag : 0;
	if (Pick<0) Pick = Rows.IndexOfByPredicate([this](const FLesson& R){
		return !R.Owned && R.Requirement.IsEmpty() && (!Study.Tag || (sf::SkillTags(R.Id) & Study.Tag)); });
	Study.Pick = -1;
	if (Pick<0) Pick = StudyView()[0];
	Study.Pick = FMath::Clamp(Pick,0,Rows.Num()-1);
	Study.First = FMath::Max(0,StudyView().Find(Study.Pick)-StudyRows()+1);
	SceneAge = 0;
}

TArray<int32> ASFBattleManager::StudyView() const
{
	const auto& Rows = Study.Pages[Study.Page];
	TArray<int32> View;
	for (int32 I=0; I<Rows.Num();)
	{
		int32 End = I+1;
		while (End<Rows.Num() && Rows[End].Id==Rows[I].Id) ++End;
		if (!Study.Tag || Study.Page!=0 || (sf::SkillTags(Rows[I].Id) & Study.Tag))
		{
			int32 Shown = I;
			while (Shown<End-1 && Rows[Shown].Owned) ++Shown;
			View.Add(Study.Pick>=I && Study.Pick<End ? Study.Pick : Shown);
		}
		I = End;
	}
	return View;
}

void ASFBattleManager::StudySelect(int32 Code, bool bConfirm)
{
	if (State != ESFState::Learning) return;
	if (Code == FCampMenu::Back) { if (bConfirm) CampBack(); return; }
	if (!Study.Tree.empty()) { TreeSelect(Code,bConfirm); return; }
	const auto& Rows = Study.Pages[Study.Page];
	if (Code == FStudy::Grow) { if (bConfirm && !Study.Prompt && Rows.IsValidIndex(Study.Pick)) OpenTree(Rows[Study.Pick].Id); return; }
	if (!Study.Prompt && Rows.IsValidIndex(Code))
	{
		if (Study.Pick != Code)
		{
			Study.Pick = Code;
			const TArray<int32> View = StudyView();
			const int32 At = View.Find(Code);
			Study.First = FMath::Clamp(Study.First,At-StudyRows()+1,FMath::Max(0,At));
			SceneAge = 0;
			Sfx(TEXT("menu_move"));
		}
		return;
	}
	if (!bConfirm) return;
	if (!Study.Prompt && Code>=FStudy::Tab && Code<FStudy::Tab+5)
	{
		if (!Study.Pages[Code-FStudy::Tab].IsEmpty()) OpenStudy(Code-FStudy::Tab);
		return;
	}
	if (!Study.Prompt && Study.Page==0 && (Code==FStudy::Cycle || (Code>=FStudy::Filter && Code<FStudy::Rank)))
	{
		if (Study.Tags.IsEmpty()) return;
		const int32 At = Code==FStudy::Cycle ? (Study.Tags.Find(Study.Tag)+1) % Study.Tags.Num() : Code-FStudy::Filter;
		if (!Study.Tags.IsValidIndex(At) || Study.Tags[At]==Study.Tag) return;
		Study.Tag = Study.Tags[At];
		OpenStudy(0);
		Sfx(TEXT("menu_move"));
		return;
	}
	if (!Study.Prompt && Code>FStudy::Rank && Code<=FStudy::Rank+3)
	{
		const int32 At = Rows.IndexOfByPredicate([&](const FLesson& R){ return R.Id==Rows[Study.Pick].Id && R.Rank==Code-FStudy::Rank; });
		if (At!=INDEX_NONE) StudySelect(At,true);
		return;
	}
	if (!Study.Prompt && (Code==FStudy::Prev || Code==FStudy::Next))
	{
		Camp.Ally = (Camp.Ally + Camp.Allies.Num() + (Code==FStudy::Next ? 1 : -1)) % Camp.Allies.Num();
		OpenStudy(Study.Page);
		return;
	}
	if (Code!=-1 && Code!=(Study.Prompt ? FStudy::Accept : FStudy::Buy)) return;
	const auto& Row = Rows[Study.Pick];
	auto& U = Battle.units[Camp.Allies[Camp.Ally]];
	if (Row.Passive && Row.Owned)
	{
		if (!sf::WearPassive(U,Row.Id)) return;
		Sfx(TEXT("menu_confirm"));
		const int32 Top = Study.First;
		OpenStudy(Study.Page,Study.Pick);
		Study.First = Top;
		return;
	}
	if (Row.Owned || !Row.Requirement.IsEmpty() || Row.Cost<=0 || Row.Cost>U.job.jp ||
		Battle.SpellLv(U,Row.Id)+1!=Row.Rank || Battle.LearnCost(U,Row.Id)!=Row.Cost)
	{
		Sfx(TEXT("menu_denied"));
		return;
	}
	if (!Study.Prompt) { Study.Prompt = true; Sfx(TEXT("menu_confirm")); return; }
	if (Battle.Learn(U,Row.Id)) Sfx(TEXT("menu_confirm"));
	else Sfx(TEXT("menu_denied"));
	const int32 First = Study.First;
	OpenStudy(Study.Page,Study.Pick);
	Study.First = First;
}
