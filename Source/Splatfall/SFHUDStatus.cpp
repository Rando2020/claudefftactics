// The status screen: a full page for one unit, with its painted portrait, standing figure, stats, equipment and skills.
// In battle it's there to read, for allies and enemies alike. Before a battle the same page changes equipment.
#include "SFHUD.h"

#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Texture2D.h"
#include "SFArt.h"
#include "SFBattleManager.h"

using namespace SFArt;

namespace
{
const TCHAR* const SlotNames[sf::SLOTS] = {TEXT("Weapon"), TEXT("Head"), TEXT("Body"), TEXT("Accessory")};
const TCHAR* const SlotIcons[sf::SLOTS] = {TEXT("slot_weapon"), TEXT("slot_head"), TEXT("slot_body"), TEXT("slot_accessory")};
const FLinearColor UpGreen(.5f, .92f, .45f), DownRed(1.f, .42f, .34f), PanelEdge(.62f, .54f, .38f);

struct FStatRow
{
	const TCHAR* Name;
	const TCHAR* Icon;
	int32 sf::Stats::* Field;
	int32 Cap; // what a full bar means
};
const FStatRow StatTable[7] = {
	{TEXT("Attack"), TEXT("stat_pa"), &sf::Stats::pa, 22}, {TEXT("Magic"), TEXT("stat_ma"), &sf::Stats::ma, 22}, {TEXT("Defence"), TEXT("stat_def"), &sf::Stats::def, 14},
	{TEXT("Resistance"), TEXT("stat_mdef"), &sf::Stats::mdef, 14}, {TEXT("Speed"), TEXT("stat_spd"), &sf::Stats::spd, 14}, {TEXT("Move"), TEXT("stat_move"), &sf::Stats::move, 7},
	{TEXT("Jump"), TEXT("stat_jump"), &sf::Stats::jump, 6}};

sf::Stats Totals(const sf::Unit& U)
{
	sf::Stats T;
	T.hp = U.hpMax; T.mp = U.mpMax; T.pa = U.pa; T.ma = U.ma; T.def = U.def; T.mdef = U.mdef; T.spd = U.spd; T.move = U.move; T.jump = U.jump;
	return T;
}

struct FBonus { FString Text; bool bGood; };
TArray<FBonus> Bonuses(const sf::Item& It)
{
	TArray<FBonus> Out;
	auto Add = [&Out](const TCHAR* Name, int32 V) { if (V != 0) Out.Add({FString::Printf(TEXT("%s %+d"), Name, V), V > 0}); };
	Add(TEXT("HP"), It.add.hp);
	Add(TEXT("MP"), It.add.mp);
	for (const FStatRow& R : StatTable) Add(R.Name, It.add.*R.Field);
	if (It.fireproof) Out.Add({TEXT("Fireproof"), true});
	if (It.sureFooted) Out.Add({TEXT("Sure-footed"), true});
	return Out;
}
FString BonusLine(const sf::Item& It)
{
	FString L;
	for (const FBonus& B : Bonuses(It)) L += (L.IsEmpty() ? TEXT("") : TEXT("   ")) + B.Text;
	return L;
}

// the unit as it would be with the highlighted item on, for the before / after numbers
bool Trial(const FSFStatusScreen& St, const sf::Unit& U, sf::Unit& Out)
{
	if (!St.bPicker || !St.Picks.IsValidIndex(St.PickSel)) return false;
	Out = U;
	return sf::Battle::Equip(Out, St.Sel, std::string(TCHAR_TO_UTF8(*St.Picks[St.PickSel])));
}

const TCHAR* KindName(const sf::Resolved& R)
{
	if (R.id == "haste" || R.id == "slow") return TEXT("Time");
	switch (R.kind)
	{
	case sf::Kind::Mag: return TEXT("Magic");
	case sf::Kind::Heal: return TEXT("Healing");
	case sf::Kind::Buff: return TEXT("Protection");
	case sf::Kind::Thrown: return TEXT("Thrown");
	default: return TEXT("Weapon skill");
	}
}
// what a skill leaves on the ground
bool GroundEffect(const std::string& Id, FString& Text, FString& IconId, FLinearColor& Col)
{
	if (Id == "fireball" || Id == "bomb" || Id == "firewall" || Id == "sunfall") { Text = TEXT("Sets the ground on fire"); IconId = TEXT("fx_fire"); Col = FLinearColor(1.f, .5f, .2f); return true; }
	if (Id == "downpour") { Text = TEXT("Soaks the ground: freezes and conducts"); IconId = TEXT("fx_ice"); Col = FLinearColor(.36f, .7f, 1.f); return true; }
	if (Id == "frost" || Id == "flashfreeze" || Id == "tempest" || Id == "winterhold") { Text = TEXT("Freezes the ground: units slide"); IconId = TEXT("fx_ice"); Col = FLinearColor(.6f, .88f, 1.f); return true; }
	if (Id == "sanctuary" || Id == "haven") { Text = TEXT("Consecrates the ground: heals your side"); IconId = TEXT("fx_holy"); Col = FLinearColor(1.f, .86f, .45f); return true; }
	return false;
}
// a skill as the unit would cast it; one it hasn't learned yet is shown at rank 1
sf::Resolved SkillView(const sf::Battle& B, const sf::Unit& U, const std::string& Id)
{
	if (B.SpellLv(U, Id) > 0) return B.AbFor(U, Id);
	sf::Unit Taught = U;
	Taught.job.learned[Id] = 1;
	return B.AbFor(Taught, Id);
}
float Ease(float T) { T = FMath::Clamp(T, 0.f, 1.f); return 1.f - FMath::Pow(1.f - T, 3.f); }
} // namespace

// ------------------------------------------------------------------ small pieces
int32 ASFHUD::StatusHitAt(const FVector2D& ScreenPos) const
{
	for (int32 i = StatusHits.Num() - 1; i >= 0; --i)
		if (StatusHits[i].Value.IsInside(ScreenPos)) return StatusHits[i].Key;
	return -1;
}

void ASFHUD::HitBox(int32 Code, float X, float Y, float W, float H) { StatusHits.Add(TPair<int32, FBox2D>(Code, FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H)))); }

void ASFHUD::Tex(UTexture2D* T, float X, float Y, float W, float H, const FLinearColor& Tint)
{
	if (T) DrawTexture(T, X, Y, W, H, 0.f, 0.f, 1.f, 1.f, Tint, BLEND_Translucent);
}

void ASFHUD::DrawFigure(const std::string& Cls, float X, float Y, float Tall, const FLinearColor& Tint)
{
	UTexture2D* T = Figure(Cls);
	if (!T) return;
	// eight frames of breathing, cross-faded so it's smooth; X, Y is where the feet stand, Tall the height of a knight
	const float Px = FigureCell * Tall / 415.f, Uw = 1.f / FigureCols, Vh = 1.f / FigureRows, F = FMath::Fmod(HudTime * 3.f, 8.f);
	const int32 A = FMath::FloorToInt(F) % 8, B = (A + 1) % 8;
	auto Draw = [&](int32 i, float Alpha) {
		DrawTexture(T, X - Px * .5f, Y - Px + FigureFoot * Px / FigureCell, Px, Px, (i % FigureCols) * Uw, (i / FigureCols) * Vh, Uw, Vh, WithA(Tint, Tint.A * Alpha), BLEND_Translucent);
	};
	Draw(A, 1.f);
	Draw(B, FMath::Frac(F));
}

void ASFHUD::Head(const FString& Str, float X, float Y, float W)
{
	const float s = UIScale;
	Txt(Str, X, Y, Serif(), 28.f * s, Gold);
	const float Tw = Measure(Str, Serif(), 28.f * s).X + 18.f * s;
	Hair(X + Tw, Y + 19.f * s, W - Tw, .7f, 0.f, PanelEdge);
}

// ------------------------------------------------------------------ the page
void ASFHUD::DrawStatus(ASFBattleManager* M)
{
	StatusHits.Reset();
	const sf::Battle& B = M->GetBattle();
	const FSFStatusScreen& St = M->GetStatus();
	if (St.Unit < 0 || St.Unit >= static_cast<int32>(B.units.size())) return;
	const sf::Unit& U = B.units[St.Unit];
	const float s = UIScale, SW = Canvas->ClipX, SH = Canvas->ClipY;
	const float Open = Ease(St.Age / .3f), Page = Ease(St.UnitAge / .32f);
	const FLinearColor Cc = ClassColor(U.cls);
	const bool bAlly = U.team == sf::Team::Player;
	UFont* Sf = Serif();

	// backdrop: near-black, washed with the class colour from the left
	Quad(0.f, 0.f, SW, SH, WithA(Cc * .20f, .97f * Open), WithA(FLinearColor(.012f, .013f, .018f), .97f * Open), WithA(FLinearColor(.006f, .006f, .009f), .985f * Open), WithA(Cc * .07f, .97f * Open));
	if (Open < .3f) return;

	// everything is laid out on a 1920 x 1080 page, centred on wider screens
	const float Ox = (SW - 1920.f * s) * .5f;
	auto Xp = [Ox, s](float V) { return Ox + V * s; };

	// the portrait, large, melting into the page
	const float Slide = (1.f - Page) * -46.f * s;
	if (UTexture2D* Art = FullPortrait(ToStr(U.name)) ? FullPortrait(ToStr(U.name)) : SFArt::Portrait(ToStr(U.name)))
	{
		const float Ph = 830.f * s, Pw = Ph * Art->GetSizeX() / FMath::Max(1, Art->GetSizeY());
		const float Px = Xp(300.f) - Pw * .5f + Slide, Py = 172.f * s;
		Tex(Art, Px, Py, Pw, Ph, FLinearColor(1.f, 1.f, 1.f, Page));
		const FLinearColor Edge = FMath::Lerp(Cc * .12f, FLinearColor(.01f, .01f, .014f), .4f);
		FadeV(Px - 4.f, Py + Ph * .68f, Pw + 8.f, Ph * .32f + 3.f, WithA(Edge, 0.f), WithA(Edge, 1.f));
		const float Rx = Px + Pw * .72f, Rw = Pw * .28f + 6.f;
		Quad(Rx, Py, Rw, Ph * .3f, WithA(Edge, 0.f), WithA(Edge, 0.f), WithA(Edge, .9f), WithA(Edge, 0.f));
		FadeH(Rx, Py + Ph * .3f, Rw, Ph * .7f, Edge, 0.f, .9f);
	}

	// name plate over the portrait's foot
	Outlined(ToStr(U.name), Xp(64.f), 838.f * s, Sf, 86.f * s, Parch);
	Txt(ToStr(U.label), Xp(68.f), 934.f * s, Sf, 34.f * s, Gold);
	const float Lw = Measure(ToStr(U.label), Sf, 34.f * s).X;
	Txt(bAlly ? TEXT("Ally") : TEXT("Enemy"), Xp(68.f) + Lw + 22.f * s, 940.f * s, Sf, 28.f * s, bAlly ? Ally : Foe);
	Hair(Xp(64.f), 928.f * s, 480.f * s, .9f, 0.f, bAlly ? Ally : Foe);

	// title
	const FString Title = M->AtCamp() && St.bEdit ? TEXT("Party management") : St.bEdit ? TEXT("Prepare for battle") : TEXT("Status");
	Txt(Title, Xp(64.f), 34.f * s, Sf, 50.f * s, Parch);
	if (St.bEdit)
	{
		const sf::Stage& Sg = M->GetStage();
		Txt(FString::Printf(TEXT("%s  \u00B7  %s"), UTF8_TO_TCHAR(Sg.chapter), UTF8_TO_TCHAR(Sg.title)), Xp(66.f), 94.f * s, Sf, 26.f * s, Gold);
	}
	StatusTabs(M, Xp(1860.f), 36.f * s);
	Hair(Xp(64.f), 136.f * s, 1796.f * s, .75f, .12f, PanelEdge);

	if (St.bEdit && bAlly && !St.bPicker)
	{
		const TCHAR* Tabs[]={TEXT("Gear"),TEXT("Jobs"),TEXT("Learn"),TEXT("Secondary"),TEXT("Passive")};
		for (int32 I=0;I<5;++I)
		{
			const float X=Xp(590+I*170);
			DrawRect(WithA(Gold,I==St.Academy?.19f:.05f),X,44*s,162*s,52*s);
			TxtCenter(Tabs[I],X+81*s,53*s,Sf,26*s,I==St.Academy?Gold:Parch);
			HitBox(400+I,X,44*s,162*s,52*s);
		}
		Txt(TEXT("J   Cycle tabs"),Xp(592),102*s,Sans(),18*s,Gold);
	}
	if (St.Academy)
	{
		const auto Rows=sf::Training(B,U,St.Academy);
		const int32 Count=int32(Rows.size()), First=FMath::Clamp(St.Row-4,0,FMath::Max(0,Count-8));
		Txt(FString::Printf(TEXT("%d JP    /    %d HP    %d MP    %d ATK    %d MAG"),U.job.jp,U.hpMax,U.mpMax,U.pa,U.ma),Xp(660),166*s,Sf,32*s,Gold);
		const FString Second=U.job.secondary.empty()?FString(TEXT("None")):ToStr(sf::Abilities().at(U.job.secondary).name);
		const FString Class2=U.job.second.empty()?FString():FString(TEXT("Second class   "))+(U.job.second=="shaper"?FString(TEXT("Landshaper")):U.job.second=="chrono"?FString(TEXT("Time Mage")):ToStr(U.job.second))+TEXT("       ");
		Txt(Class2+TEXT("Secondary   ")+Second+TEXT("       Passive   ")+(sf::FindPassive(U.job.passive)?FString(UTF8_TO_TCHAR(sf::FindPassive(U.job.passive)->name)):FString(TEXT("None"))),Xp(660),218*s,Sans(),23*s,Parch);
		for (int32 I=First;I<FMath::Min(Count,First+8);++I)
		{
			const auto& R=Rows[I];
			const float Y=(274+(I-First)*70)*s;
			const bool Pick=I==St.Row;
			const auto RowInk=St.Academy==1?ClassColor(R.id):Cc;
			DrawRect(WithA(RowInk,Pick?.31f:.085f),Xp(650),Y,1190*s,63*s);
			if (Pick) DrawRect(WithA(Gold,.75f+.2f*FMath::Sin(HudTime*4)),Xp(650),Y,5*s,63*s);
			const std::string Symbol=R.id=="shaper"?"downpour":R.id=="chrono"?"haste":St.Academy==1?(R.id=="knight"?"guard":R.id=="mage"?"fireball":"renewal"):sf::ElementFX(R.id);
			if (UTexture2D* Icon=AbilityIcon(ToStr(Symbol),1)) Tex(Icon,Xp(671),Y+6*s,50*s,50*s,FLinearColor::White);
			else Diamond(Xp(696),Y+31*s,10*s,Pick?Gold:RowInk);
			Txt(ToStr(R.label),Xp(745),Y+11*s,Sf,31*s,Pick?Gold:Parch);
			TxtRight(ToStr(R.state),Xp(1808),Y+14*s,Sans(),24*s,R.enabled?Gold:Grey);
			HitBox(500+I,Xp(650),Y,1190*s,63*s);
		}
		if (St.Row>=0 && St.Row<Count)
		{
			const auto& R=Rows[St.Row];
			Txt(ToStr(R.detail),Xp(655),862*s,Sans(),21*s,Parch);
			const TCHAR* Help=St.Armed>=0?TEXT("Confirm again to commit     /     Esc cancels"):
				St.Academy==1?TEXT("Incompatible gear returns to the bag. Check Gear before battle."):
				St.Academy==3?TEXT("Take a second class whole, or borrow one skill you bought in another job."):
				St.Academy==4?TEXT("Buy a passive in Learn, then equip it on any job."):TEXT("Spend JP earned by using skills. Purchased ranks remain selectable.");
			Txt(Help,Xp(655),909*s,Sans(),23*s,Gold);
		}
		Txt(FString::Printf(TEXT("%d / %d     Wheel  Browse      Q / E  Hero      Enter  Select      Esc  Back"),St.Row+1,Count),Xp(655),1004*s,Sans(),22*s,Parch);
		return;
	}
	StatusStats(M, Xp(640.f), 166.f * s, 520.f * s);
	StatusGear(M, Xp(1230.f), 166.f * s, 630.f * s);
	StatusSkills(M, Xp(1230.f), 526.f * s, 630.f * s);
	StatusDetail(M, Xp(640.f), 838.f * s, 1220.f * s, 150.f * s);
	if (St.bPicker) StatusPicker(M, Xp(1230.f), 166.f * s, 630.f * s);

	// begin button
	if (St.bEdit)
	{
		const int32 Code = M->StatusRows() - 1;
		const bool bSel = St.Sel == Code && !St.bPicker;
		const float Bw = 330.f * s, Bh = 58.f * s, Bx = Xp(1860.f) - Bw, By = 1004.f * s;
		const float Pulse = bSel ? .85f + .15f * FMath::Sin(HudTime * 4.f) : .32f;
		Quad(Bx, By, Bw, Bh, WithA(GoldDeep, .25f * Pulse), WithA(Gold, .95f * Pulse), WithA(GoldDeep, .95f * Pulse), WithA(GoldDeep, .2f * Pulse));
		Hair(Bx, By, Bw, 0.f, 1.f, Gold);
		Hair(Bx, By + Bh, Bw, 0.f, 1.f, Gold);
		TxtRight(M->AtCamp() ? TEXT("Party roster") : TEXT("Continue to story"), Bx + Bw - 26.f * s, By + 9.f * s, Sf, 36.f * s, bSel ? FLinearColor(1.f, .97f, .88f) : Parch);
		HitBox(Code, Bx, By, Bw, Bh);
	}

	// keys
	float Kx = Xp(64.f), Kw = 0.f;
	const float Ky = 1018.f * s;
	auto Key = [&](const TCHAR* K, const TCHAR* Label) {
		KeyCap(K, Kx, Ky, Kw);
		Kx += Kw + 6.f * s;
		if (!Label) return;
		Txt(Label, Kx + 4.f * s, Ky - 1.f * s, Sf, 25.f * s, WithA(Parch, .8f));
		Kx += Measure(Label, Sf, 25.f * s).X + 34.f * s;
	};
	Key(TEXT("Q"), nullptr);
	Key(TEXT("E"), TEXT("Next unit"));
	if (St.bEdit) Key(TEXT("Enter"), St.bPicker ? TEXT("Equip") : TEXT("Change"));
	Key(TEXT("Esc"), TEXT("Back"));
}

void ASFHUD::StatusTabs(ASFBattleManager* M, float RightX, float Y)
{
	const sf::Battle& B = M->GetBattle();
	const FSFStatusScreen& St = M->GetStatus();
	const float s = UIScale, Sz = (St.bEdit ? 42.f : 74.f) * s, Gap = (St.bEdit ? 4.f : 10.f) * s;
	const int32 N = M->AtCamp() ? M->Camp.Allies.Num() : static_cast<int32>(B.units.size());
	float X = RightX - N * Sz - (N - 1) * Gap;
	if (!M->AtCamp())
		for (int32 i = 1; i < N; ++i)
			if (B.units[i].team != B.units[i-1].team) X -= 26.f * s;
	for (int32 Tab = 0; Tab < N; ++Tab)
	{
		const int32 i = M->AtCamp() ? M->Camp.Allies[Tab] : Tab;
		const sf::Unit& U = B.units[i];
		if (!M->AtCamp() && i > 0 && U.team != B.units[i - 1].team) X += 26.f * s;
		const bool bSel = i == St.Unit;
		const FLinearColor Team = U.team == sf::Team::Player ? Ally : Foe;
		const float Yy = bSel ? Y - 4.f * s : Y;
		if (bSel) DrawRect(WithA(Gold, 1.f), X - 3.f * s, Yy - 3.f * s, Sz + 6.f * s, Sz + 6.f * s);
		Portrait(i, X, Yy, Sz, Sz);
		if (!bSel) DrawRect(FLinearColor(0.f, 0.f, 0.f, U.alive ? .42f : .8f), X, Yy, Sz, Sz);
		DrawRect(Team, X, Yy + Sz, Sz, 4.f * s);
		HitBox(100 + i, X, Yy, Sz, Sz);
		X += Sz + Gap;
	}
}

// ------------------------------------------------------------------ stats
void ASFHUD::StatusStats(ASFBattleManager* M, float X, float Y, float W)
{
	const FSFStatusScreen& St = M->GetStatus();
	const sf::Unit& U = M->GetBattle().units[St.Unit];
	const float s = UIScale, Grow = Ease(St.UnitAge / .5f);
	UFont* Sf = Serif();
	sf::Unit Try;
	const bool bTry = Trial(St, U, Try);
	const sf::Stats Now = Totals(U), Then = bTry ? Totals(Try) : Now;

	auto Vital = [&](const TCHAR* Label, int32 Cur, int32 Max, int32 NewMax, float Yy, const FLinearColor& A, const FLinearColor& Bc) {
		Txt(Label, X, Yy, Sf, 32.f * s, Parch);
		const FString MaxText = FString::Printf(TEXT("/ %d"), NewMax);
		TxtRight(MaxText, X + W, Yy + 4.f * s, Sf, 28.f * s, NewMax > Max ? UpGreen : NewMax < Max ? DownRed : ParchDim);
		TxtRight(FString::FromInt(FMath::Min(Cur, NewMax)), X + W - Measure(MaxText, Sf, 28.f * s).X - 10.f * s, Yy - 5.f * s, Sf, 40.f * s, Parch);
		Bar(X, Yy + 44.f * s, W, 11.f * s, Grow * Cur / FMath::Max(1, Max), A, Bc);
	};
	Vital(TEXT("HP"), U.hp, U.hpMax, Then.hp, Y, HpA, HpB);
	Vital(TEXT("MP"), U.mp, U.mpMax, Then.mp, Y + 74.f * s, MpA, MpB);

	float Yy = Y + 162.f * s;
	for (const FStatRow& R : StatTable)
	{
		const int32 V = Now.*R.Field, V2 = Then.*R.Field, Base = U.base.*R.Field;
		Tex(ItemIcon(R.Icon), X, Yy + 2.f * s, 30.f * s, 30.f * s, WithA(Gold, .9f));
		Txt(R.Name, X + 44.f * s, Yy, Sf, 29.f * s, Parch);
		// bar: the unit's own stat, then what its equipment adds, then what the highlighted item would change
		const float Bx = X + 212.f * s, Bw = 178.f * s, By = Yy + 14.f * s, Bh = 9.f * s, K = Bw / R.Cap;
		DrawRect(FLinearColor(1.f, 1.f, 1.f, .08f), Bx, By, Bw, Bh);
		const float Own = FMath::Clamp(static_cast<float>(FMath::Min(Base, V)), 0.f, static_cast<float>(R.Cap)) * K * Grow;
		const float All = FMath::Clamp(static_cast<float>(V), 0.f, static_cast<float>(R.Cap)) * K * Grow;
		Quad(Bx, By, Own, Bh, WithA(ParchDim, .75f), Parch, Parch, WithA(ParchDim, .75f));
		if (All > Own) DrawRect(Gold, Bx + Own, By, All - Own, Bh);
		if (V2 != V)
		{
			const float To = FMath::Clamp(static_cast<float>(V2), 0.f, static_cast<float>(R.Cap)) * K;
			const float Bl = .6f + .4f * FMath::Sin(HudTime * 6.f);
			DrawRect(WithA(V2 > V ? UpGreen : DownRed, Bl), Bx + FMath::Min(All, To), By, FMath::Abs(To - All), Bh);
		}
		TxtRight(FString::FromInt(V2), X + W - 62.f * s, Yy - 3.f * s, Sf, 34.f * s, V2 > V ? UpGreen : V2 < V ? DownRed : Parch);
		const int32 Extra = V2 != V ? V2 - V : V - Base;
		if (Extra != 0) TxtRight(FString::Printf(TEXT("%+d"), Extra), X + W, Yy + 4.f * s, Sf, 25.f * s, V2 != V ? (Extra > 0 ? UpGreen : DownRed) : Gold);
		Yy += 43.f * s;
	}

	// conditions, and the character standing beside them
	Yy = Y + 484.f * s;
	Head(TEXT("Condition"), X, Yy, W);
	Yy += 46.f * s;
	struct FCond { FString Name; const TCHAR* Icon; FLinearColor Col; };
	TArray<FCond> Conds;
	auto Turns = [](const TCHAR* Name, int32 T) { return FString::Printf(TEXT("%s, %d turn%s"), Name, T, T == 1 ? TEXT("") : TEXT("s")); };
	if (U.st.prison > 0) Conds.Add({TEXT("Frozen in place"), TEXT("fx_ice"), FLinearColor(.65f, .9f, 1.f)});
	if (U.st.paralyzed > 0) Conds.Add({TEXT("Paralyzed, loses a turn"), TEXT("st_slow"), FLinearColor(1.f, .9f, .4f)});
	if (U.st.numb > 0) Conds.Add({FString::Printf(TEXT("Numb, Move -%d"), sf::NUMB_MOVE), TEXT("st_slow"), FLinearColor(1.f, .9f, .4f)});
	if (U.st.burn > 0) Conds.Add({Turns(TEXT("Burn"), U.st.burn), TEXT("fx_fire"), FLinearColor(1.f, .5f, .25f)});
	if (U.st.slow > 0) Conds.Add({Turns(TEXT("Slow"), U.st.slow), TEXT("st_slow"), FLinearColor(.7f, .75f, .9f)});
	if (U.st.warded > 0) Conds.Add({Turns(TEXT("Warded"), U.st.warded), TEXT("stat_spd"), FLinearColor(1.f, .95f, .7f)});
	if (U.st.haste > 0) Conds.Add({Turns(TEXT("Haste"), U.st.haste), TEXT("stat_spd"), FLinearColor(1.f, .8f, .4f)});
	if (U.st.protect > 0) Conds.Add({Turns(TEXT("Protect"), U.st.protect), TEXT("st_protect"), FLinearColor(1.f, .85f, .45f)});
	if (U.st.regen > 0) Conds.Add({Turns(TEXT("Regen"), U.st.regen), TEXT("st_regen"), FLinearColor(.55f, 1.f, .6f)});
	if (bTry ? Try.fireproof : U.fireproof) Conds.Add({TEXT("Fireproof"), TEXT("fx_fire"), FLinearColor(1.f, .7f, .4f)});
	if (bTry ? Try.sureFooted : U.sureFooted) Conds.Add({TEXT("Sure-footed on ice"), TEXT("fx_ice"), FLinearColor(.65f, .9f, 1.f)});
	if (Conds.Num() == 0) Txt(U.alive ? TEXT("In good shape") : TEXT("Fallen"), X, Yy, Sf, 27.f * s, ParchDim);
	for (int32 i = 0; i < Conds.Num() && i < 3; ++i)
	{
		Tex(ItemIcon(Conds[i].Icon), X, Yy + 1.f * s, 28.f * s, 28.f * s, Conds[i].Col);
		Txt(Conds[i].Name, X + 40.f * s, Yy, Sf, 27.f * s, Conds[i].Col);
		Yy += 38.f * s;
	}

	const float Fx = X + W - 104.f * s, Fy = Y + 636.f * s;
	const FLinearColor Team = U.team == sf::Team::Player ? Ally : Foe;
	for (int32 k = 0; k < 2; ++k) // a small plinth
	{
		const float Rw = (76.f - k * 8.f) * s, Rh = Rw * .36f;
		const FLinearColor Pc = k == 0 ? WithA(Team, .55f) : FLinearColor(.03f, .032f, .04f, 1.f);
		TArray<FVector2D> P;
		for (int32 a = 0; a < 24; ++a) P.Add(FVector2D(Fx + FMath::Cos(a * UE_TWO_PI / 24.f) * Rw, Fy + FMath::Sin(a * UE_TWO_PI / 24.f) * Rh));
		for (int32 a = 1; a < 23; ++a) Tri(P[0], P[a], P[a + 1], Pc);
	}
	DrawFigure(U.cls, Fx, Fy + 6.f * s, (U.cls == "brute" ? 126.f : 146.f) * s, U.alive ? FLinearColor::White : FLinearColor(.3f, .3f, .35f, .8f));
}

// ------------------------------------------------------------------ equipment
void ASFHUD::StatusGear(ASFBattleManager* M, float X, float Y, float W)
{
	const FSFStatusScreen& St = M->GetStatus();
	const sf::Unit& U = M->GetBattle().units[St.Unit];
	const float s = UIScale, Rh = 70.f * s;
	UFont* Sf = Serif();
	Head(TEXT("Equipment"), X, Y, W);
	for (int32 k = 0; k < sf::SLOTS; ++k)
	{
		const float Yy = Y + 46.f * s + k * (Rh + 6.f * s);
		const float In = Ease((St.UnitAge - k * .04f) / .25f);
		const bool bSel = St.Sel == k;
		const sf::Item* It = sf::FindItem(U.gear[k]);
		FadeH(X, Yy, W, Rh, bSel ? FMath::Lerp(Ink, GoldDeep, .75f) : FLinearColor(.07f, .072f, .085f), .92f * In, bSel ? .25f * In : .3f * In);
		if (bSel)
		{
			Hair(X, Yy, W, 1.f, .1f, Gold);
			Hair(X, Yy + Rh, W, 1.f, .1f, Gold);
			const float Nx = X - 16.f * s + FMath::Sin(HudTime * 5.f) * 3.f * s;
			Tri(FVector2D(Nx - 14.f * s, Yy + Rh * .5f - 11.f * s), FVector2D(Nx, Yy + Rh * .5f), FVector2D(Nx - 14.f * s, Yy + Rh * .5f + 11.f * s), Gold);
		}
		// icon plate
		const float Ip = Rh - 10.f * s;
		Quad(X + 5.f * s, Yy + 5.f * s, Ip, Ip, FLinearColor(.16f, .15f, .14f, In), FLinearColor(.10f, .095f, .09f, In), FLinearColor(.045f, .043f, .045f, In), FLinearColor(.09f, .085f, .08f, In));
		Tex(ItemIcon(It ? ToStr(It->id) : FString(SlotIcons[k])), X + 12.f * s, Yy + 12.f * s, Ip - 14.f * s, Ip - 14.f * s, WithA(It ? (It->fireproof || It->sureFooted ? FLinearColor(.6f, .85f, 1.f) : Gold) : Grey, (It ? 1.f : .5f) * In));
		const float Tx = X + Rh + 14.f * s;
		Txt(It ? ToStr(It->name) : FString(TEXT("Nothing")), Tx, Yy + 5.f * s, Sf, 31.f * s, WithA(It ? Parch : Grey, In));
		if (It) Txt(BonusLine(*It), Tx, Yy + 40.f * s, Sf, 22.f * s, WithA(bSel ? Parch : ParchDim, In));
		TxtRight(SlotNames[k], X + W - 14.f * s, Yy + 9.f * s, Sf, 22.f * s, WithA(ParchDim, .8f * In));
		HitBox(k, X, Yy, W, Rh);
	}
}

// ------------------------------------------------------------------ skills
void ASFHUD::StatusSkills(ASFBattleManager* M, float X, float Y, float W)
{
	const sf::Battle& B = M->GetBattle();
	const FSFStatusScreen& St = M->GetStatus();
	const sf::Unit& U = B.units[St.Unit];
	const float s = UIScale;
	const int32 N = static_cast<int32>(U.spells.size());
	const bool bAlly = U.team == sf::Team::Player, bLong = N > 3;
	// a few skills get a tall row each; a long spell book gets slim rows that scroll
	const int32 Shown = bLong ? 5 : N;
	const float Rh = (bLong ? 46.f : 78.f) * s, Step = Rh + (bLong ? 4.f : 6.f) * s, List = W - (bLong ? 16.f * s : 0.f);
	UFont* Sf = Serif();
	const FString Jp = FString::Printf(TEXT("Lv %d   %d/100 EXP   %d JP"), U.job.level, U.job.exp, U.job.jp);
	const float JpW = bAlly ? Measure(Jp, Sf, 28.f * s).X + 14.f * s : 0.f;
	Head(M->SkillsetName(U.cls), X, Y, W - JpW);
	if (bAlly) TxtRight(Jp, X + W, Y, Sf, 28.f * s, Gold);
	const int32 Sk = St.Sel - sf::SLOTS;
	if (St.Sel < sf::SLOTS) SkillTop = 0;
	else if (Sk < N) SkillTop = FMath::Clamp(SkillTop, Sk - Shown + 1, Sk);
	SkillTop = FMath::Clamp(SkillTop, 0, FMath::Max(0, N - Shown));
	if (bLong)
	{
		const float Tall = Shown * Step - 4.f * s, Ty = Y + 46.f * s;
		DrawRect(FLinearColor(1.f, 1.f, 1.f, .08f), X + W - 6.f * s, Ty, 6.f * s, Tall);
		DrawRect(WithA(Gold, .8f), X + W - 6.f * s, Ty + Tall * SkillTop / N, 6.f * s, Tall * Shown / N);
	}
	for (int32 k = SkillTop; k < FMath::Min(N, SkillTop + Shown); ++k)
	{
		const std::string& Id = U.spells[k];
		const sf::Resolved R = SkillView(B, U, Id);
		const int32 Levels = static_cast<int32>(R.base->levels.size()), Known = FMath::Min(B.SpellLv(U, Id), Levels), Cost = B.LearnCost(U, Id);
		const float Yy = Y + 46.f * s + (k - SkillTop) * Step;
		const float In = Ease((St.UnitAge - .1f - (k - SkillTop) * .04f) / .25f), Lit = In * (Known > 0 ? 1.f : .5f);
		const bool bSel = St.Sel == sf::SLOTS + k;
		FadeH(X, Yy, List, Rh, bSel ? FMath::Lerp(Ink, GoldDeep, .75f) : FLinearColor(.07f, .072f, .085f), .92f * In, bSel ? .25f * In : .3f * In);
		if (bSel)
		{
			Hair(X, Yy, List, 1.f, .1f, Gold);
			Hair(X, Yy + Rh, List, 1.f, .1f, Gold);
			const float Nx = X - 16.f * s + FMath::Sin(HudTime * 5.f) * 3.f * s;
			Tri(FVector2D(Nx - 14.f * s, Yy + Rh * .5f - 11.f * s), FVector2D(Nx, Yy + Rh * .5f), FVector2D(Nx - 14.f * s, Yy + Rh * .5f + 11.f * s), Gold);
		}
		const float Pad = (bLong ? 3.f : 5.f) * s, Tx = X + Rh + 14.f * s;
		UTexture2D* Painted = AbilityIcon(ToStr(Id), Known);
		// a plain symbol stands in until the skill has a painting
		UTexture2D* Symbol = Painted ? Painted : ItemIcon(R.kind == sf::Kind::Buff ? TEXT("st_protect") : TEXT("slot_weapon"));
		Tex(Symbol, X + Pad, Yy + Pad, Rh - Pad * 2.f, Rh - Pad * 2.f, WithA(Painted ? FLinearColor::White : Gold, Lit));
		const FLinearColor MpCol = WithA(Known > 0 && U.mp < R.mp ? DownRed : FLinearColor(.6f, .8f, 1.f), Lit);
		FString Gt, Gi;
		FLinearColor Gc;
		const bool bGround = GroundEffect(Id, Gt, Gi, Gc);
		HitBox(sf::SLOTS + k, X, Yy, List, Rh);
		if (bLong)
		{
			Txt(ToStr(R.name), Tx, Yy + 7.f * s, Sf, 27.f * s, WithA(Parch, Lit));
			if (bGround) Tex(ItemIcon(Gi), X + 316.f * s, Yy + 11.f * s, 24.f * s, 24.f * s, WithA(Gc, Lit));
			if (Known > 0)
			{
				if (Levels > 1) for (int32 p = 0; p < Levels; ++p) Diamond(X + 370.f * s + p * 23.f * s, Yy + Rh * .5f, 8.f * s, p < Known ? WithA(Gold, In) : FLinearColor(.22f, .21f, .2f, In));
				TxtRight(FString::Printf(TEXT("%d MP"), R.mp), X + List - 14.f * s, Yy + 9.f * s, Sf, 25.f * s, MpCol);
			}
			else if (Cost > 0) TxtRight(FString::Printf(TEXT("%s   %d JP"), B.Prerequisite(U, Id) ? TEXT("Camp") : TEXT("Locked"), Cost), X + List - 14.f * s, Yy + 10.f * s, Sf, 23.f * s, WithA(U.job.jp >= Cost && B.Prerequisite(U, Id) ? UpGreen : ParchDim, In));
			continue;
		}
		Txt(ToStr(R.name), Tx, Yy + 6.f * s, Sf, 32.f * s, WithA(Parch, Lit));
		if (Levels > 1)
		{
			// rank marks, and how close the job points are to the next one
			for (int32 p = 0; p < Levels; ++p) Diamond(Tx + 10.f * s + p * 25.f * s, Yy + 58.f * s, 9.f * s, p < Known ? WithA(Gold, In) : FLinearColor(.22f, .21f, .2f, In));
			const float Bx = Tx + 88.f * s;
			if (Cost > 0)
			{
				Bar(Bx, Yy + 54.f * s, 130.f * s, 7.f * s, FMath::Min(1.f, static_cast<float>(U.job.jp) / Cost), CtA, CtB);
				Txt(FString::Printf(TEXT("Rank %d: %d JP"), Known + 1, Cost), Bx + 146.f * s, Yy + 43.f * s, Sf, 21.f * s, WithA(U.job.jp >= Cost ? UpGreen : ParchDim, In));
			}
			else if (Known >= Levels) Txt(TEXT("Mastered"), Bx, Yy + 43.f * s, Sf, 22.f * s, WithA(Gold, In));
		}
		else Txt(KindName(R), Tx, Yy + 43.f * s, Sf, 22.f * s, WithA(ParchDim, In));
		TxtRight(FString::Printf(TEXT("%d MP"), R.mp), X + W - 14.f * s, Yy + 8.f * s, Sf, 28.f * s, MpCol);
		if (bGround) Tex(ItemIcon(Gi), X + W - 44.f * s, Yy + 43.f * s, 28.f * s, 28.f * s, WithA(Gc, In));
	}
}

// ------------------------------------------------------------------ what the highlighted row does
void ASFHUD::StatusDetail(ASFBattleManager* M, float X, float Y, float W, float H)
{
	const sf::Battle& B = M->GetBattle();
	const FSFStatusScreen& St = M->GetStatus();
	const sf::Unit& U = B.units[St.Unit];
	const float s = UIScale;
	UFont* Sf = Serif();
	Quad(X, Y, W, H, FLinearColor(.06f, .062f, .075f, .95f), FLinearColor(.035f, .036f, .045f, .8f), FLinearColor(.02f, .02f, .026f, .8f), FLinearColor(.03f, .031f, .038f, .95f));
	Hair(X, Y, W, .9f, .15f, PanelEdge);
	Hair(X, Y + H, W, .5f, .1f, PanelEdge);
	const float Tx = X + 24.f * s;

	if (St.Sel < sf::SLOTS)
	{
		const FString PickId = St.bPicker && St.Picks.IsValidIndex(St.PickSel) ? St.Picks[St.PickSel] : ToStr(U.gear[St.Sel]);
		const sf::Item* It = sf::FindItem(std::string(TCHAR_TO_UTF8(*PickId)));
		Txt(It ? ToStr(It->name) : FString(St.bPicker ? TEXT("Take it off") : TEXT("Nothing equipped")), Tx, Y + 14.f * s, Sf, 34.f * s, Gold);
		if (It)
		{
			Txt(ToStr(It->desc), Tx, Y + 58.f * s, Sf, 27.f * s, Parch);
			float Bx = Tx;
			for (const FBonus& Bn : Bonuses(*It))
			{
				Txt(Bn.Text, Bx, Y + 100.f * s, Sf, 27.f * s, Bn.bGood ? UpGreen : DownRed);
				Bx += Measure(Bn.Text, Sf, 27.f * s).X + 30.f * s;
			}
		}
		if (St.bEdit && !St.bPicker && U.team == sf::Team::Player)
		{
			int32 N = 0;
			for (const std::string& Id : M->GetGear().bag)
				if (const sf::Item* Bi = sf::FindItem(Id)) N += static_cast<int32>(Bi->slot) == St.Sel && sf::Battle::CanEquip(U, *Bi);
			TxtRight(N > 0 ? FString::Printf(TEXT("%d in the bag"), N) : FString(TEXT("Nothing else fits")), X + W - 24.f * s, Y + 18.f * s, Sf, 25.f * s, N > 0 ? UpGreen : ParchDim);
		}
		return;
	}
	const int32 Sk = St.Sel - sf::SLOTS;
	if (Sk >= static_cast<int32>(U.spells.size()))
	{
		Txt(UTF8_TO_TCHAR(M->GetStage().title), Tx, Y + 14.f * s, Sf, 34.f * s, Gold);
		const TArray<FString> Goal = Wrap(UTF8_TO_TCHAR(M->GetStage().goal), Sf, 28.f * s, W - 60.f * s);
		for (int32 i = 0; i < Goal.Num(); ++i) Txt(Goal[i], Tx, Y + (60.f + i * 36.f) * s, Sf, 28.f * s, Parch);
		return;
	}
	const std::string& Id = U.spells[Sk];
	const sf::Resolved R = SkillView(B, U, Id);
	const int32 Known = B.SpellLv(U, Id), Cost = B.LearnCost(U, Id);
	Txt(ToStr(R.name), Tx, Y + 12.f * s, Sf, 34.f * s, Gold);
	const float Nw = Measure(ToStr(R.name), Sf, 34.f * s).X;
	const FString Facts = FString::Printf(TEXT("%s   \u00B7   Power x%.2f   \u00B7   %s"), KindName(R), R.power,
		R.range <= 0 ? TEXT("Around the caster") : *FString::Printf(TEXT("Range %d"), R.range));
	Txt(Facts, Tx + Nw + 26.f * s, Y + 20.f * s, Sf, 24.f * s, ParchDim);
	Txt(ToStr(R.desc), Tx, Y + 56.f * s, Sf, 27.f * s, Parch);
	FString Gt, Gi;
	FLinearColor Gc;
	float Bx = Tx;
	if (GroundEffect(Id, Gt, Gi, Gc))
	{
		Tex(ItemIcon(Gi), Bx, Y + 101.f * s, 30.f * s, 30.f * s, Gc);
		Txt(Gt, Bx + 40.f * s, Y + 101.f * s, Sf, 26.f * s, Gc);
		Bx += 40.f * s + Measure(Gt, Sf, 26.f * s).X + 40.f * s;
	}
	if (Cost > 0 && Known < static_cast<int32>(R.base->levels.size()))
	{
		const FString Next = Known > 0 ? FString::Printf(TEXT("Rank %d: %s"), Known + 1, *ToStr(R.base->levels[Known].desc))
			: sf::Ultimate(Id) ? FString::Printf(TEXT("Unlock in Prepare > Learn, for %d JP"), Cost)
			: FString::Printf(TEXT("Learn in Prepare > Learn, for %d JP"), Cost);
		if (Bx + Measure(Next, Sf, 24.f * s).X < X + W - 190.f * s) Txt(Next, Bx, Y + 102.f * s, Sf, 24.f * s, ParchDim);
	}

	// its reach on a small board seen from the usual angle: tiles it can target, and the area it covers
	const float Cs = 9.5f * s, Mx = X + W - 92.f * s, My = Y + H * .5f;
	const int32 Rg = FMath::Max(R.range, 0), Ao = Id == "slam" || R.leap ? 1 : R.aoe, Far = FMath::Min(Rg, 6);
	const int32 HitX = R.minRange > 0 || Rg > 0 ? FMath::Max(1, FMath::Min(Rg, 4)) : 0;
	for (int32 Gx = -6; Gx <= 6; ++Gx)
		for (int32 Gz = -6; Gz <= 6; ++Gz)
		{
			const int32 Dist = FMath::Abs(Gx) + FMath::Abs(Gz);
			const bool bReach = Dist <= Far && Dist >= R.minRange && (!R.line || Gx == 0 || Gz == 0);
			const bool bArea = R.line ? Gz == 0 && Gx >= 1 && Gx <= Rg : FMath::Abs(Gx - HitX) + FMath::Abs(Gz) <= Ao;
			const bool bSelf = Dist == 0;
			if (!bReach && !bArea && !bSelf) continue;
			const float Px = Mx + (Gx - Gz) * Cs, Py = My + (Gx + Gz) * Cs * .55f;
			const FLinearColor Cl = bSelf ? Parch : bArea ? FLinearColor(1.f, .55f, .15f) : FLinearColor(.45f, .66f, .12f, .55f);
			const float Dx = Cs * .88f, Dy = Cs * .48f;
			Tri(FVector2D(Px, Py - Dy), FVector2D(Px + Dx, Py), FVector2D(Px, Py + Dy), Cl);
			Tri(FVector2D(Px, Py - Dy), FVector2D(Px - Dx, Py), FVector2D(Px, Py + Dy), Cl);
		}
}

// ------------------------------------------------------------------ choosing an item
void ASFHUD::StatusPicker(ASFBattleManager* M, float X, float Y, float W)
{
	const FSFStatusScreen& St = M->GetStatus();
	const float s = UIScale, Rh = 66.f * s;
	UFont* Sf = Serif();
	const float Top = Y + 46.f * s + (St.Sel + 1) * 76.f * s; // opens under the slot
	const float H = St.Picks.Num() * (Rh + 4.f * s) + 20.f * s;
	DrawRect(FLinearColor(0.f, 0.f, 0.f, .5f), X, Top, W, Canvas->ClipY - Top - 246.f * s);
	DrawRect(FLinearColor(.028f, .029f, .036f, .995f), X, Top, W, H);
	Hair(X, Top, W, 1.f, .4f, Gold);
	Hair(X, Top + H, W, 1.f, .4f, Gold);
	for (int32 i = 0; i < St.Picks.Num(); ++i)
	{
		const float Yy = Top + 10.f * s + i * (Rh + 4.f * s);
		const bool bSel = i == St.PickSel;
		const sf::Item* It = sf::FindItem(std::string(TCHAR_TO_UTF8(*St.Picks[i])));
		if (bSel)
		{
			FadeH(X + 8.f * s, Yy, W - 16.f * s, Rh, GoldDeep, .85f, .15f);
			Hair(X + 8.f * s, Yy, W - 16.f * s, 1.f, .1f, Gold);
			Hair(X + 8.f * s, Yy + Rh, W - 16.f * s, 1.f, .1f, Gold);
		}
		Tex(ItemIcon(It ? ToStr(It->id) : FString(SlotIcons[St.Sel])), X + 20.f * s, Yy + 10.f * s, 46.f * s, 46.f * s, It ? (It->fireproof || It->sureFooted ? FLinearColor(.6f, .85f, 1.f) : Gold) : Grey);
		Txt(It ? ToStr(It->name) : FString(TEXT("Take it off")), X + 84.f * s, Yy + (It ? 4.f : 16.f) * s, Sf, 30.f * s, It ? Parch : ParchDim);
		if (It) Txt(BonusLine(*It), X + 84.f * s, Yy + 37.f * s, Sf, 22.f * s, bSel ? Parch : ParchDim);
		HitBox(200 + i, X, Yy, W, Rh);
	}
}
