// Included inside SFHUDLearning.inl, which provides the panel and text helpers.
const auto* Tree = sf::FindTree(Study.Tree);
if (!Tree) return;
const auto Grown = sf::TreeOf(U,Study.Tree);
const int32 Known = B.SpellLv(U,Study.Tree);
const FString SkillName = ToStr(sf::Abilities().at(Study.Tree).name);
Box(0,0,1672,941,FLinearColor(.006f,.006f,.02f,.72f));
Box(0,0,1672,71,FLinearColor(.005f,.008f,.022f,.62f));
IconAt(6,59,36,74);
Label(TEXT("Skill Tree"),100,-2,70,Cream);
Rule(28,71,1616);
Diamond(L+1500*S,T+36*S,13*S,Brass);
Label(FString::Printf(TEXT("%d JP"),U.job.jp),1585,11,43,Cream,true);
const auto Skills = M->TreeSkills();
for (int32 i=0;i<int32(Skills.size());++i)
{
	const float X=42+i*300;
	const bool On=Skills[i]==Study.Tree;
	Box(X,95,286,76,On ? FLinearColor(.37f,.17f,.048f,.94f) : StudyInk);
	Box(X,95,286,2,On ? Brass : Thin);
	Tex(AbilityIcon(ToStr(Skills[i]),1),L+(X+8)*S,T+103*S,60*S,60*S);
	Fit(ToStr(sf::Abilities().at(Skills[i]).name),X+80,114,33,196,Cream);
	Hit(StudyMenu::TreeTab+i,X,95,286,76);
}
FrameBox(42,193,1050,634);
Box(70,418,164,164,Brass);
Tex(AbilityIcon(ToStr(Study.Tree),Known),L+73*S,T+421*S,158*S,158*S);
Fit(SkillName,152,590,35,190,Cream,true);
Stroke(268,304,268,716,Thin,2);
Stroke(234,500,268,500,Thin,2);
for (int32 Branch=0;Branch<3;++Branch)
{
	const float Y=230+Branch*206;
	for (int32 Step=0;Step<2;++Step)
	{
		const auto& Words=Tree->steps[Branch][Step];
		const float X=302+Step*394;
		const bool Have=Grown.own[Branch]>Step, Lit=Have && Grown.live==Branch, On=Study.Branch==Branch && Study.Step==Step;
		const bool Next=Grown.own[Branch]==Step;
		Stroke(Step ? X-34 : 268,Y+74,X,Y+74,Have ? Brass : Thin,2);
		Box(X-3,Y-3,366,154,On ? Cream : Lit ? Brass : Thin);
		Box(X,Y,360,148,Lit ? FLinearColor(.24f,.075f,.012f) : Have ? FLinearColor(.075f,.038f,.022f) : Navy);
		const FLinearColor Ink=Have || Next ? Cream : FLinearColor(.5f,.43f,.33f);
		Fit(UTF8_TO_TCHAR(Words.name),X+18,Y+8,35,226,Ink);
		const FString Badge=Lit ? FString(TEXT("Active")) : Have ? FString(TEXT("Owned")) : FString::Printf(TEXT("%d JP"),sf::TREE_JP[Step]);
		Fit(Badge,X+302,Y+13,27,96,Brass,true);
		float WordPx=25;
		auto Words2=Wrap(UTF8_TO_TCHAR(Words.text),Serif(),WordPx*S,326*S);
		while (Words2.Num()>3 && WordPx>16) { WordPx-=1; Words2=Wrap(UTF8_TO_TCHAR(Words.text),Serif(),WordPx*S,326*S); }
		for (int32 i=0;i<Words2.Num();++i) Label(Words2[i],X+18,Y+54+i*WordPx*1.12f,WordPx,Ink);
		Hit(StudyMenu::Node+Branch*2+Step,X-3,Y-3,366,154);
	}
}
FrameBox(1116,193,514,634);
const auto& Picked=Tree->steps[Study.Branch][Study.Step];
Fit(UTF8_TO_TCHAR(Picked.name),1140,200,44,466,Cream);
// The board shows a real cast by this character on test foes, with this step active.
const sf::TreeView View7=sf::PreviewTree(U,Study.Tree,Study.Branch,Study.Step);
for (int32 Z=0;Z<7;++Z) for (int32 X=0;X<7;++X)
{
	const auto& Cell=View7.cells[Z][X];
	const float CellX=1170+X*58, CellY=262+Z*58;
	const FLinearColor Ground=Cell.ground==sf::Field::Fire ? FLinearColor(.2f,.035f,.006f) : Cell.ground==sf::Field::Ice ? FLinearColor(.055f,.25f,.42f) : FLinearColor(.02f,.018f,.05f);
	Box(CellX,CellY,55,55,Ground);
	if (Cell.hit) Box(CellX+6,CellY+6,43,43,FLinearColor(.58f,.1f,.012f));
	if (Cell.damage) Label(FString::FromInt(Cell.damage),CellX+27,CellY+14,24,Cream,true);
	if (Cell.arrow.x || Cell.arrow.z)
	{
		const FVector2D Mid(L+(CellX+27)*S,T+(CellY+27)*S), Way(Cell.arrow.x,Cell.arrow.z), Side(-Cell.arrow.z,Cell.arrow.x);
		Tri(Mid+Way*17*S,Mid-Way*11*S+Side*14*S,Mid-Way*11*S-Side*14*S,Brass);
	}
}
Label(TEXT("Numbers: damage      Arrow: thrown here"),1373,674,23,Cream,true);
const int32 OwnSteps=Grown.own[Study.Branch];
const bool HaveIt=OwnSteps>Study.Step, NextUp=OwnSteps==Study.Step;
const int32 StepCost=sf::TREE_JP[Study.Step];
const bool CanAct=HaveIt || (NextUp && U.job.jp>=StepCost);
const FString Act=HaveIt ? (Grown.live==Study.Branch ? FString(TEXT("Turn off")) : FString(TEXT("Use this branch"))) :
	!NextUp ? TEXT("Needs ")+FString(UTF8_TO_TCHAR(Tree->steps[Study.Branch][0].name)) :
	CanAct ? FString::Printf(TEXT("Learn for %d JP"),StepCost) : FString::Printf(TEXT("Need %d more JP"),StepCost-U.job.jp);
Box(1147,732,452,66,CanAct ? Brass : Thin);
Box(1151,736,444,58,CanAct ? FLinearColor(.84f,.43f,.09f) : Navy);
Fit(Act,1373,743,38,420,CanAct ? Navy : Cream,true);
if (CanAct) Hit(StudyMenu::Buy,1147,732,452,66);
Box(0,867,1672,74,StudyInk);
Rule(28,867,1616);
Fit(TEXT("Arrows   Choose      Enter   Learn or switch      Tab   Next skill      One branch is active at a time"),45,884,29,1380,Cream);
Label(TEXT("Esc    Back"),1480,882,31,Cream);
Hit(Menu::Back,1460,869,195,70);
if (Study.Prompt)
{
	StatusHits.Reset();
	Box(0,0,1672,941,FLinearColor(0,0,.01f,.59f));
	FrameBox(469,322,734,280);
	Fit(TEXT("Learn ")+FString(UTF8_TO_TCHAR(Picked.name))+TEXT("?"),836,341,54,680,Cream,true);
	Label(FString::Printf(TEXT("Spend %d JP     /     %d JP remaining"),StepCost,U.job.jp-StepCost),836,423,34,Brass,true);
	Box(840,506,324,66,Brass);
	Label(TEXT("Esc    Cancel"),666,519,35,Cream,true);
	Label(TEXT("Enter    Learn"),1002,519,35,Navy,true);
	Hit(Menu::Back,508,506,324,66);
	Hit(StudyMenu::Accept,840,506,324,66);
}
