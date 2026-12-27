// Included inside DrawCamp to share its reference canvas, type and input regions.
using StudyMenu = ASFBattleManager::FStudy;
const auto& Study = M->Study;
const auto& U = B.units[C.Allies[C.Ally]];
const auto& Rows = Study.Pages[Study.Page];
const auto& Lesson = Rows[Study.Pick];
const int32 Hero = U.cls=="mage" ? 0 : U.cls=="knight" ? 1 : 2;
const FLinearColor StudyInk(.014f,.013f,.037f,.82f), Thin(.85f,.56f,.28f,.47f);
auto FrameBox = [&](float X,float Y,float Wid,float Tall){
	Box(X,Y,Wid,Tall,StudyInk);
	Rule(X,Y,Wid); Rule(X,Y+Tall,Wid);
	Box(X,Y,2,Tall,Thin); Box(X+Wid,Y,2,Tall,Thin);
};
auto Fit = [&](const FString& Str,float X,float Y,float Size,float MaxW,FLinearColor Color,bool Center=false){
	const float Px=Size*FMath::Min(1.f,MaxW*S/FMath::Max(1.f,float(Measure(Str,Serif(),Size*S).X)));
	Label(Str,X,Y+(Size-Px)*.5f,Px,Color,Center);
};
auto Stroke = [&](float X,float Y,float X2,float Y2,FLinearColor Color,float Width){
	DrawLine(L+X*S,T+Y*S,L+X2*S,T+Y2*S,Color,Width*S);
};
auto Sprite = [&](UTexture2D* Img,float A,float D,float DU,float DV,float X,float Y,float Wid,float Tall){
	if (Img) DrawTexture(Img,L+X*S,T+Y*S,Wid*S,Tall*S,A,D,DU,DV);
};
if (!Study.Tree.empty())
{
#include "SFHUDSkillTree.inl"
	return;
}
Box(0,0,1672,941,FLinearColor(.006f,.006f,.02f,.25f));
Sprite(Panel(TEXT("Camp/Teachers")),Hero/3.f,0,1.f/3,1,0,68,512,873);
Box(0,0,1672,71,FLinearColor(.005f,.008f,.022f,.62f));
IconAt(6,59,36,74);
Label(TEXT("Learn Abilities"),100,-2,70,Cream);
Rule(28,71,1616);
Diamond(L+1500*S,T+36*S,13*S,Brass);
Label(FString::Printf(TEXT("%d JP"),U.job.jp),1585,11,43,Cream,true);
FrameBox(40,736,356,96);
IconAt(7,96,784,88);
Label(ToStr(U.name),150,736,54,Cream);
Label(ToStr(U.label),151,788,33,Cream);
const TCHAR* Tabs[] = {Hero==1 ? TEXT("Skills") : TEXT("Spells"),TEXT("Passives"),TEXT("Resonance"),TEXT("Mastery"),TEXT("Ultimates")};
const int Glyphs[] = {1,7,2,0,5};
for (int32 i=0;i<5;++i)
{
	const float X=512+i*223;
	const bool Enabled=!Study.Pages[i].IsEmpty();
	Box(X,125,220,52,Study.Page==i ? FLinearColor(.37f,.17f,.048f,.94f) : StudyInk);
	Box(X,124,220,2,Study.Page==i ? Brass : Thin);
	Box(X,125,2,52,Thin);
	IconAt(Glyphs[i],X+31,151,47);
	Label(Tabs[i],X+124,132,33,Enabled ? Cream : Thin,true);
	if (Enabled) Hit(StudyMenu::Tab+i,X,124,220,54);
}
Rule(512,177,1115);
const bool Filtered=Study.Page==0 && !Study.Tags.IsEmpty();
const float ListTop=Filtered ? 243 : 201;
FrameBox(512,ListTop,545,778-ListTop);
if (Filtered)
{
	float Total=0;
	for (int32 Tag : Study.Tags) Total+=Measure(ASFBattleManager::TagLabel(Tag),Serif(),25*S).X/S+28;
	const float Shrink=FMath::Min(1.f,545/Total);
	float X=512;
	for (int32 i=0;i<Study.Tags.Num();++i)
	{
		const FString Name=ASFBattleManager::TagLabel(Study.Tags[i]);
		const float Wid=(Measure(Name,Serif(),25*S).X/S+28)*Shrink;
		const bool On=Study.Tags[i]==Study.Tag;
		Box(X,194,Wid-6,38,On ? FLinearColor(.37f,.17f,.048f,.94f) : StudyInk);
		Box(X,232,Wid-6,2,On ? Brass : Thin);
		Label(Name,X+(Wid-6)*.5f,197+(1-Shrink)*12,25*Shrink,Cream,true);
		Hit(StudyMenu::Filter+i,X,190,Wid-2,46);
		X+=Wid;
	}
}
FrameBox(1087,201,539,577);
auto LessonIcon = [&](const std::string& Id,int32 Rank){
	if (const auto School=sf::ElementFX(Id); School=="guard" || School=="runeblade")
	{
		if (Id=="guard" || Id=="bastion") return Icon(Id=="guard" ? TEXT("iron") : TEXT("eternal"));
		if (Id=="runeblade" || Id=="prismatic") return Icon(Id=="runeblade" ? TEXT("lionheart") : TEXT("execution"));
	}
	if (auto* Found=AbilityIcon(ToStr(Id),Rank)) return Found;
	return Icon(TEXT("impact"));
};
const TArray<int32> View=M->StudyView();
const int32 Visible=M->StudyRows();
for (int32 Line=Study.First;Line<View.Num() && Line<Study.First+Visible;++Line)
{
	const int32 i=View[Line];
	const auto& R=Rows[i];
	const float Y=ListTop+16+78*(Line-Study.First);
	if (i==Study.Pick) Highlight(519,Y,533,74);
	else Box(552,Y+74,483,1,Thin);
	Box(573,Y+5,66,65,Brass);
	if (R.Secret) { Box(575,Y+7,62,61,Navy); Label(TEXT("?"),606,Y+13,44,Cream,true); }
	else Tex(LessonIcon(R.Passive ? R.Id : R.Ability.id,R.Rank),L+575*S,T+(Y+7)*S,62*S,61*S);
	Fit(R.Title,657,Y+14,40,273,Cream);
	if (R.Worn) Label(TEXT("On"),1003,Y+18,34,Brass,true);
	else if (R.Owned)
	{
		Stroke(991,Y+37,1001,Y+48,Brass,4);
		Stroke(1001,Y+48,1020,Y+23,Brass,4);
	}
	else if (!R.Requirement.IsEmpty())
	{
		Box(996,Y+20,18,18,Brass); Box(1000,Y+24,10,14,Navy);
		Box(992,Y+33,26,21,Brass); Box(1003,Y+39,4,9,Navy);
	}
	else Label(FString::Printf(TEXT("%d JP"),R.Cost),993,Y+18,34,Brass,true);
	Hit(i,519,Y,533,77);
}
if (View.Num()>Visible)
{
	const float Track=759-ListTop-19;
	Box(1048,ListTop+19,3,Track,Thin);
	Box(1047,ListTop+19+Track*Study.First/View.Num(),5,Track*float(Visible)/View.Num(),Brass);
}
const int32 Ranks=Study.Page==3 || Lesson.Secret || Lesson.Passive ? 1 : int32(sf::Abilities().at(Lesson.Id).levels.size());
Fit(Lesson.Title,1132,201,55,Ranks>1 ? 340 : 462,Cream);
if (Ranks>1) for (int32 i=1;i<=Ranks;++i)
{
	const float X=1482+(i-1)*42;
	const bool On=i==Lesson.Rank;
	Diamond(L+X*S,T+233*S,(On ? 15 : 11)*S,On ? Brass : Thin);
	if (B.SpellLv(U,Lesson.Id)<i) Diamond(L+X*S,T+233*S,(On ? 10 : 8)*S,Navy);
	Hit(StudyMenu::Rank+i,X-21,212,42,42);
}
Rule(1113,261,485);
const auto& Ab = Lesson.Ability;
const int32 Phase = int32(FMath::Fmod(M->GetSceneAge(),2.4f)/.8f);
if (Lesson.Secret) Label(TEXT("?"),1356,300,170,Thin,true);
else if (Lesson.Passive)
{
	Box(1281,316,150,150,Lesson.Worn ? Brass : Thin);
	Tex(LessonIcon(Lesson.Id,1),L+1285*S,T+320*S,142*S,142*S);
}
else if (Lesson.Id=="fireball" && Lesson.Rank==2)
	Sprite(Panel(TEXT("Camp/Fireball")),(Phase+.04f)/3,.084f,.92f/3,.844f,1133,265,446,264);
else if (Study.Page==3)
{
	const auto& Second = Rows[(Study.Pick+1)%Rows.Num()].Ability;
	Sprite(Panel(TEXT("Camp/Chibi")),Phase/3.f,Hero*.25f+.004f,1.f/3,.24f,1216,303,280,202);
	for (int32 Side : {-1,1})
	{
		const float X=1356+Side*178;
		const float Y=385-(Phase==1 ? 14 : 0);
		Box(X-43,Y-43,86,86,Phase ? Brass : Thin);
		Tex(LessonIcon(Side<0 ? Ab.id : Second.id,2),L+(X-40)*S,T+(Y-40)*S,80*S,80*S);
		if (Phase) for (int32 j=0;j<4;++j)
			Diamond(L+(X-Side*(22+j*21))*S,T+(Y-55-j*11)*S,(4+j)*S,Brass);
	}
	if (Phase==2) Label(TEXT("+2 MP"),1356,270,36,Brass,true);
}
else
{
#include "SFHUDLessonPreview.inl"
}
for (int32 i=0;i<3;++i) Diamond(L+(1338+18*i)*S,T+523*S,5*S,i==Phase ? Brass : Thin);
if (M->HasTree(Lesson.Id))
{
	Box(1420,468,178,46,Brass);
	Box(1422,470,174,42,Navy);
	Label(TEXT("Skill tree"),1509,472,31,Cream,true);
	Hit(StudyMenu::Grow,1420,468,178,46);
}
for (int32 i=0;i<=2;++i) Box(1110,534+46*i,492,1.4f,Thin);
if (Lesson.Secret) Label(TEXT("Resonance"),1355,560,34,Brass,true);
else if (Lesson.Passive)
{
	Label(TEXT("Always on while worn"),1355,537,34,Brass,true);
	Label(TEXT("Wear one, on any class"),1355,584,32,Cream,true);
}
else if (Study.Page==3)
{
	Label(TEXT("Mastery link"),1355,537,34,Brass,true);
	Label(TEXT("Linked casts restore up to 2 MP"),1355,584,32,Cream,true);
}
else
{
	const auto& Prior = Ab.base->levels[FMath::Max(0,Lesson.Rank-2)];
	auto Stat = [&](int32 Y,const TCHAR* Name,int32 Before,int32 AfterValue,bool Percent){
		IconAt(Percent ? 7 : 1,1140,Y+20,41);
		Label(Name,1170,Y,34,Cream);
		const FString Unit = Percent ? TEXT("%") : TEXT("");
		if (Lesson.Rank>1)
		{
			Label(FString::FromInt(Before)+Unit,1390,Y,34,Cream,true);
			Stroke(1445,Y+20,1475,Y+20,Brass,2);
			Stroke(1466,Y+12,1475,Y+20,Brass,2);
			Stroke(1466,Y+28,1475,Y+20,Brass,2);
		}
		Label(FString::FromInt(AfterValue)+Unit,1535,Y,34,Brass,true);
	};
	Stat(537,TEXT("MP"),Prior.mp,Ab.mp,false);
	if (Ab.power>0) Stat(583,TEXT("Power"),FMath::RoundToInt(Prior.power*100),FMath::RoundToInt(Ab.power*100),true);
	else Stat(583,TEXT("Range"),Prior.range<0 ? Ab.base->range : Prior.range,Ab.range,false);
}
float FontPx=30;
auto Lines=Wrap(Lesson.Description,Serif(),FontPx*S,480*S);
while (Lines.Num()>2 && FontPx>16) { FontPx-=2; Lines=Wrap(Lesson.Description,Serif(),FontPx*S,480*S); }
for (int32 i=0;i<Lines.Num();++i) Label(Lines[i],1120,630+i*FontPx,FontPx,Cream);
const bool CanBuy=(Lesson.Passive && Lesson.Owned) || (!Lesson.Owned && Lesson.Requirement.IsEmpty() && U.job.jp>=Lesson.Cost);
const FString Caption=Lesson.Passive && Lesson.Owned ? (Lesson.Worn ? TEXT("Take off") : TEXT("Put on")) : Lesson.Owned ? TEXT("Learned") : !Lesson.Requirement.IsEmpty() ? Lesson.Requirement :
	CanBuy ? FString::Printf(TEXT("Learn for %d JP"),Lesson.Cost) : FString::Printf(TEXT("Need %d more JP"),Lesson.Cost-U.job.jp);
for (int32 Side : {-1,1})
{
	const FVector2D End(L+(1356+Side*208)*S,T+731*S);
	Tri(End-FVector2D(0,31)*S,End+FVector2D(Side*28,0)*S,End+FVector2D(0,31)*S,CanBuy ? Brass : Thin);
}
Box(1147,700,419,62,CanBuy ? Brass : Thin);
Box(1151,704,411,54,CanBuy ? FLinearColor(.84f,.43f,.09f) : Navy);
if (CanBuy)
{
	FadeV(L+1151*S,T+704*S,411*S,54*S,FLinearColor(1,.82f,.32f,.66f),FLinearColor(.4f,.14f,.01f,.12f));
	for (int32 Side : {-1,1}) Diamond(L+(1356+Side*189)*S,T+731*S,8*S,Navy);
}
Fit(Caption,1356,707,39,CanBuy ? 338 : 392,CanBuy ? Navy : Cream,true);
if (CanBuy) Hit(StudyMenu::Buy,1147,700,419,62);
Box(0,867,1672,74,StudyInk);
Rule(28,867,1616);
Fit(TEXT("Left / Right   Category      Up / Down   Ability      1 2 3   Level      Tab   Filter      T   Tree      Enter   Learn"),45,884,29,1060,Cream);
Label(TEXT("Q      E     Switch ally"),1148,882,31,Cream);
Hit(StudyMenu::Prev,1127,869,54,70);
Hit(StudyMenu::Next,1182,869,220,70);
Label(TEXT("Esc    Back"),1480,882,31,Cream);
Hit(Menu::Back,1460,869,195,70);
if (Study.Prompt)
{
	StatusHits.Reset();
	Box(0,0,1672,941,FLinearColor(0,0,.01f,.59f));
	FrameBox(469,322,734,280);
	Fit(TEXT("Learn ")+Lesson.Title+TEXT("?"),836,341,54,680,Cream,true);
	Label(FString::Printf(TEXT("Spend %d JP     /     %d JP remaining"),Lesson.Cost,U.job.jp-Lesson.Cost),836,423,34,Brass,true);
	Box(840,506,324,66,Brass);
	Label(TEXT("Esc    Cancel"),666,519,35,Cream,true);
	Label(TEXT("Enter    Learn"),1002,519,35,Navy,true);
	Hit(Menu::Back,508,506,324,66);
	Hit(StudyMenu::Accept,840,506,324,66);
}
