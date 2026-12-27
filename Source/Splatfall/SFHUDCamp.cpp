#include "SFHUD.h"
#include "SFLessonScene.h"
#include "Core/SFTree.h"
#include "SFBattleManager.h"
#include "SFArt.h"
#include "Engine/Canvas.h"
#include "CanvasItem.h"
#include "Engine/Texture2D.h"

void ASFHUD::DrawCamp(ASFBattleManager* M)
{
	using namespace SFArt;
	using Menu = ASFBattleManager::FCampMenu;
	const auto& C = M->Camp;
	const auto& B = M->GetBattle();
	const bool Roster = M->GetState() == ESFState::Roster;
	const float W = Canvas->ClipX, H = Canvas->ClipY;
	const float S = FMath::Min(W/1672.f, H/941.f);
	const float L = (W-1672*S)*.5f, T = (H-941*S)*.5f;
	const FLinearColor Navy(.009f,.012f,.035f), Cream(1.f,.88f,.67f), Brass(1.f,.59f,.15f);
	auto Box = [&](float X,float Y,float Wid,float Tall,FLinearColor Color){
		DrawRect(Color,L+X*S,T+Y*S,Wid*S,Tall*S);
	};
	auto Hit = [&](int32 Id,float X,float Y,float Wid,float Tall){
		HitBox(Id,L+X*S,T+Y*S,Wid*S,Tall*S);
	};
	auto Label = [&](const FString& Str,float X,float Y,float Size,FLinearColor Color,bool Center=false){
		if (Center) TxtCenter(Str,L+X*S,T+Y*S,Serif(),Size*S,Color);
		else Txt(Str,L+X*S,T+Y*S,Serif(),Size*S,Color);
	};
	auto Rule = [&](float X,float Y,float Width){
		Box(X,Y,Width,1.7f,Brass);
		for (float End : {X,X+Width})
		{
			Diamond(L+End*S,T+Y*S,7*S,Brass);
			Diamond(L+End*S,T+Y*S,3*S,Navy);
		}
	};
	auto Highlight = [&](float X,float Y,float Wid,float Tall){
		FadeH(L+X*S,T+Y*S,Wid*S,Tall*S,FLinearColor(.55f,.26f,.045f),.18f,.75f);
		Box(X,Y,Wid,2,Brass);
		Box(X,Y+Tall-2,Wid,2,Brass);
		const float A=L+(X+14)*S, D=T+(Y+Tall*.5f)*S;
		Tri({A,D-11*S},{A+16*S,D},{A,D+11*S},Cream);
	};
	// Only sample the paintings and ornamental glyphs. Labels, selection and gauges are live.
	auto Art = [&](UTexture2D* Img,float U,float V,float UW,float VH,float X,float Y,float Wid,float Tall){
		if (Img) DrawTexture(Img,L+X*S,T+Y*S,Wid*S,Tall*S,U/1672.f,V/941.f,UW/1672.f,VH/941.f, FLinearColor::White, BLEND_Translucent);
	};
	DrawRect(Navy,0,0,W,H);
	UTexture2D* Backdrop = Panel(M->GetState() != ESFState::Camp ? TEXT("Camp/Glade") : TEXT("Camp/Scouting"));
	Tex(Backdrop,L,T,1672*S,941*S);
	UTexture2D* Trim = Panel(TEXT("Camp/Ornaments"));
	auto IconAt = [&](int32 Cell,float X,float Y,float Size){
		if (Trim) DrawTexture(Trim,L+(X-Size*.5f)*S,T+(Y-Size*.5f)*S,Size*S,Size*S,
			(Cell%3)/3.f,(Cell/3)/3.f,1.f/3,1.f/3);
	};
	if (M->GetState() == ESFState::Learning)
	{
#include "SFHUDLearning.inl"
		return;
	}
	int32 Ready = 0;
	for (int32 Id : C.Allies) if (M->CanStudy(B.units[Id])) ++Ready;
	if (!Roster)
	{
		FadeH(L,T,545*S,941*S,Navy,.72f,0.f);
		Rule(78,64,65); Rule(307,64,102);
		const int32 Chapter = M->GetStageIndex()+1;
		const FString Number = Chapter <= 3 ? FString::ChrN(Chapter,'I') : FString::FromInt(Chapter);
		Label(TEXT("CHAPTER  ")+Number,225,45,31,Brass,true);
		Label(TEXT("Party Camp"),232,76,86,Cream,true);
		IconAt(7,232,191,87);
		const TCHAR* Rows[] = {TEXT("Party"),TEXT("Learn Abilities"),TEXT("Equipment"),TEXT("Inventory"),TEXT("Journal"),TEXT("World Map")};
		for (int32 i=0;i<Menu::Rows;++i)
		{
			const float Y = i==Menu::Depart ? 685 : 262+62*i;
			if (i==C.Row) Highlight(18,Y-30,412,60);
			IconAt(i,94,Y,60);
			Label(Rows[i],142,Y-23,39,Cream);
			Hit(i,18,Y-30,412,60);
		}
		Rule(44,637,350); Rule(44,742,350);
		Label(ToStr(M->GetStage().title),72,562,30,Brass);
		Diamond(L+68*S,T+790*S,10*S,Brass);
		Label(Ready ? FString::Printf(TEXT("%d %s can learn abilities"),Ready, Ready==1 ? TEXT("ally") : TEXT("allies"))
			: FString(TEXT("Earn JP in battle to train")),95,770,31,Cream);
		if (C.bOverlay)
		{
			Box(0,0,1672,941,WithA(Navy,.58f));
			Box(480,165,790,610,Brass); Box(482,167,786,606,WithA(Navy,.98f));
			Label(Rows[C.Row],535,194,54,Cream);
			Rule(535,268,680);
			if (C.Row == Menu::Journal)
			{
				Label(ToStr(M->GetStage().title),535,306,40,Brass);
				float Y = 385;
				for (const FString& Line : Wrap(ToStr(M->GetStage().goal),Serif(),34*S,655*S))
				{
					Label(Line,535,Y,34,Cream);
					Y += 46;
				}
			}
			else
			{
				const auto& Bag = M->GetGear().bag;
				if (Bag.empty()) Label(TEXT("No spare equipment"),535,306,34,Cream);
				for (int32 i=C.Scroll;i<FMath::Min(C.Scroll+8,int32(Bag.size()));++i)
				{
					const float Y=293+49*(i-C.Scroll);
					if (const sf::Item* Item=sf::FindItem(Bag[i]))
					{
						Tex(ItemIcon(ToStr(Item->id)),L+535*S,T+Y*S,40*S,40*S);
						Label(ToStr(Item->name),595,Y,33,Cream);
					}
				}
				if (Bag.size()>8) Label(TEXT("Up / Down   Scroll"),535,700,28,Brass);
			}
			Label(TEXT("Back"),1095,700,34,Brass);
			Hit(Menu::Back,480,165,790,610);
		}
	}
	else
	{
		FadeV(L,T,1672*S,941*S,WithA(Navy,.25f),WithA(Navy,.12f));
		UTexture2D* Sheet = Panel(TEXT("Camp/Portraits"));
		IconAt(6,66,35,77);
		Label(TEXT("Party Roster"),111,-1,70,Cream);
		Label(FString::Printf(TEXT("%d allies"),C.Allies.Num()),1465,13,40,Cream);
		Rule(29,70,1614); Rule(29,838,1614);
		const int32 First = (C.Ally/4)*4, Count = FMath::Min(4,C.Allies.Num()-First);
		for (int32 i=First;i<First+Count;++i)
		{
			const sf::Unit& U = B.units[C.Allies[i]];
			const float X=836-202*Count+404*(i-First)+10;
			const bool Focus = i==C.Ally;
			const FLinearColor Edge = Focus ? Brass : WithA(Brass,.65f);
			if (Focus) Box(X-6,100,396,706,WithA(Brass,.21f));
			Box(X,106,384,694,Edge);
			Box(X+2,108,380,690,WithA(Navy,.98f));
			const int32 Src = U.name=="Aldric" ? 176 : U.name=="Seren" ? 633 : U.name=="Lys" ? 1092 : -1;
			if (Sheet && Src>=0) Art(Sheet,Src,110,408,433,X+2,108,380,404);
			else Portrait(U.id,L+(X+2)*S,T+108*S,380*S,404*S);
			Box(X,512,384,2,Edge);
			Label(ToStr(U.name),X+192,520,54,Cream,true);
			Label(ToStr(U.label),X+192,578,36,Cream,true);
			Rule(X+20,632,344);
			for (int32 j=0;j<2;++j)
			{
				const float Y=650+41*j;
				const int Value=j ? U.mp : U.hp, MaxValue=j ? U.mpMax : U.hpMax;
				Label(j ? TEXT("MP") : TEXT("HP"),X+20,Y,33,Cream);
				Label(FString::Printf(TEXT("%d/%d"),Value,MaxValue),X+119,Y,33,Cream,true);
				Box(X+175,Y+11,190,19,Cream);
				Bar(L+(X+177)*S,T+(Y+13)*S,186*S,15*S,float(Value)/FMath::Max(1,MaxValue),j?MpA:HpA,j?MpB:HpB);
			}
			if (Focus) Highlight(X+2,741,380,57);
			else Box(X+2,741,380,1,Edge);
			Label(FString::Printf(TEXT("Lv %d    %d EXP    %d JP"),U.job.level,U.job.exp,U.job.jp),X+192,744,29,Cream,true);
   Bar(L+(X+32)*S,T+782*S,320*S,7*S,U.job.exp/100.f,GoldDeep,Gold);
   for (float Corner : {X,X+384}) for (float Y : {106.f,800.f})
			{
				Diamond(L+Corner*S,T+Y*S,9*S,Edge);
				Diamond(L+Corner*S,T+Y*S,4*S,Navy);
			}
			Hit(Menu::Card+i,X,106,384,694);
		}
		const TCHAR* Commands[] = {TEXT("Status"),TEXT("Equipment"),TEXT("Learn Abilities"),TEXT("World Map")};
		const float Edges[] = {38,271,566,928,1190};
		const int32 Glyph[] = {8,2,1,5};
		for (int32 i=0;i<Menu::Actions;++i)
		{
			const float X=Edges[i], Wid=Edges[i+1]-X-4;
			Box(X,855,Wid,63,Brass); Box(X+1,856,Wid-2,61,Navy);
			if (i==C.Action) Highlight(X,855,Wid,63);
			IconAt(Glyph[i],X+60,885,54);
			Label(Commands[i],X+92,864,36,Cream);
			Hit(i,X,855,Wid,63);
		}
	}
	Box(1242,858,402,58,WithA(Navy,.84f));
	Label(TEXT("Enter   Confirm"),1263,868,31,Cream);
	Label(TEXT("Esc   Back"),1485,868,31,Cream);
	Hit(Menu::Back,1470,858,174,58);
}
