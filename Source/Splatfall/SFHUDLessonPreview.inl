// Render three held illustrations of one cast. Rebuild only on a new selection.
static sflesson::Scene Scene;
if (Scene.spell.id!=Ab.id || Scene.spell.lv!=Ab.lv || Scene.before.units.empty() || Scene.before.units.front().cls!=U.cls)
{
	Scene=sflesson::Scene{};
	Scene.Build(U.cls,Ab.id,Ab.lv);
}
const auto& Spell=Scene.spell;
const auto& Id=Spell.id;
const auto Element=sf::ElementFX(Id);
const auto& Before=Scene.before;
const auto& After=Scene.after;
const auto& Board=Phase==2 ? After : Before;
const auto& Hits=Scene.result.hits;
const int32 TX=Scene.tx, TZ=Scene.tz;
const bool Healing=Spell.kind==sf::Kind::Heal;
const bool Aid=Healing || Spell.kind==sf::Kind::Buff;
const bool Cold=Element=="frost" || Id=="tempest";
const bool Storm=Element=="chain";
const bool Flame=Element=="fireball";
const FLinearColor Glow=Aid ? FLinearColor(.28f,1,.63f) : Cold ? FLinearColor(.26f,.76f,1) :
	Storm ? FLinearColor(.76f,.38f,1) : Flame ? FLinearColor(1,.29f,.045f) : Brass;
auto Ground=[](int32 X,int32 Z){ return FVector2D(1356+35*(X+Z-10),405+15*(Z-X)); };
const auto Aim=Ground(TX,TZ);
const auto Origin=Ground(Spell.originX,Spell.originZ);
auto* Grove=Panel(TEXT("Camp/Grove"));
auto* Poses=Panel(TEXT("Camp/Poses"));
auto* CastSheet=Panel(TEXT("Camp/Chibi"));
auto* Arcana=Panel(TEXT("Camp/Arcana"));
auto* ValorSheet=Panel(TEXT("Camp/Valor"));
auto* GraceSheet=Panel(TEXT("Camp/Grace"));
auto DrawLessonCell=[&](int32 Index,FVector2D At,float Size){
	if (Index<0 || Index>=75) return;
	const int32 Cell=Index%25;
	// Leave out neighbouring glows. The lower rows sit a little higher on the sheets.
	const float YCuts[3][6]={{0,249,490,741,975,1254},{0,258,491,728,958,1254},{0,250,486,712,951,1254}};
	const int32 Atlas=Index/25, Row=Cell/5;
	const float Top=YCuts[Atlas][Row]+5, Bottom=YCuts[Atlas][Row+1]-5;
	Sprite(Atlas==0 ? Arcana : Atlas==1 ? ValorSheet : GraceSheet,(Cell%5)*.2f+.005f,Top/1254.f,.19f,(Bottom-Top)/1254.f,
		At.X-Size*.5f,FMath::Max(265.f,float(At.Y-Size*.5f)),Size,Size);
};
auto Effect=[&](int32 Index,FVector2D At,float Size){
	const auto Layers=sflesson::Scene::Artwork(Index);
	DrawLessonCell(Layers.base,At,Size);
	if (Layers.accent>=0) DrawLessonCell(Layers.accent,At+FVector2D(.15f*Size,-.16f*Size),Size*.61f);
};
auto Prop=[&](int32 Cell,float X,float Y,float Size){
	Sprite(Grove,(Cell%3)/3.f,(Cell/3)/3.f,1.f/3,1.f/3,X-Size*.5f,Y-Size,Size,Size);
};
auto Rhombus=[&](FVector2D P,float Radius,FLinearColor Tint){
	const FVector2D Mid(L+P.X*S,T+P.Y*S),DX(Radius*S,0),DY(0,Radius*S*15/35);
	Tri(Mid-DX,Mid-DY,Mid+DX,Tint); Tri(Mid-DX,Mid+DY,Mid+DX,Tint);
};
auto Outline=[&](FVector2D P,FLinearColor Tint,float Thickness){
	for (int32 Side:{-1,1}) for (int32 End:{-1,1})
		Stroke(P.X+Side*35,P.Y,P.X,P.Y+End*15,Tint,Thickness);
};
auto Bolt=[&](FVector2D A,FVector2D D){
	const auto Bend=(D-A)*.32;
	auto Last=A;
	for (auto Point:{A+Bend+FVector2D(2,-9),D-Bend+FVector2D(-2,7),D})
	{
		Stroke(Last.X,Last.Y,Point.X,Point.Y,Glow,6);
		Stroke(Last.X,Last.Y,Point.X,Point.Y,Cream,2);
		Last=Point;
	}
};
// Render the earth skirt first, then tile tops. Overlay footprints only after aiming.
for (int32 X=2;X<=8;++X) for (int32 Z=2;Z<=8;++Z)
{
	const auto P=Ground(X,Z);
	if (X==2 || Z==8)
		for (int32 i=12;i>0;i-=4) Rhombus(P+FVector2D(0,i),35,FLinearColor(.102f,.049f,.091f));
}
for (int32 X=2;X<=8;++X) for (int32 Z=2;Z<=8;++Z)
{
	const auto P=Ground(X,Z);
	const auto& Tile=Board.tiles[Z][X];
	const bool Frozen=Tile.field==sf::Field::Ice;
	const bool Selected=X==TX && Z==TZ;
	const bool Lit=Phase>0 && Scene.area[Z][X] && Id!="seraph";
	Rhombus(P,35,FLinearColor(.12f,.145f,.032f));
	const int32 Surface=Frozen ? 2 : Tile.water ? 1 : 0;
	Sprite(Grove,(Surface*418+17)/1254.f,916.f/1254,388.f/1254,242.f/1254,P.X-35,P.Y-15,70,30);
	if (!Surface) Rhombus(P,35,FLinearColor(.015f,.014f,.005f,(X+Z)%2 ? .28f : .37f));
	if (Lit || Selected)
	{
		auto Tint=Phase ? Glow : Brass;
		Tint.A=Phase==2 ? .23f : .62f;
		Rhombus(P,34,Tint);
	}
	Outline(P,FLinearColor(.033f,.024f,.03f,.7f),1.25f);
}
for (int32 X=2;X<=8;++X) for (int32 Z=2;Z<=8;++Z)
{
	const auto P=Ground(X,Z);
	const auto& Tile=Board.tiles[Z][X];
	if (Phase && Scene.area[Z][X] && Id!="seraph") Outline(P,Glow,1.65f);
	if (Tile.field==sf::Field::Fire) Effect(0,P-FVector2D(0,12),36);
	if (Tile.field==sf::Field::Holy) Effect(64,P-FVector2D(0,7),29);
	if (Tile.rubble) Prop(5,P.X,P.Y+6,37);
	if (Tile.wall || (Phase==1 && Id=="icewall" && Scene.area[Z][X])) Effect(Tile.stone ? 41 : 17,P-FVector2D(0,18),55);
	if (Phase==1 && Id=="firewall" && Scene.area[Z][X]) Effect(14,P-FVector2D(0,19),55);
}
if (!Phase || Id!="seraph") Outline(Aim,Phase ? Cream : Brass,2.9f);
Prop(0,1201,368,85); Prop(2,1254,345,59); Prop(3,1159,387,48);
Prop(1,1470,349,85); Prop(4,1525,371,76); Prop(2,1558,392,47);
Prop(3,1301,501,46); Prop(5,1412,508,54);
if (Phase==1 && (Spell.chain || Id=="conduction" || Id=="fulgur"))
{
	auto Last=Origin-FVector2D(0,40);
	for (const auto& ImpactHit:Hits)
	{
		const auto& TargetUnit=Before.units[ImpactHit.unit];
		const auto Point=Ground(TargetUnit.x,TargetUnit.z)-FVector2D(0,27);
		Bolt(Id=="conduction" ? Aim : Last,Point);
		Last=Point;
	}
}
if (Phase==1 && Spell.line)
	for (int32 X=Spell.originX+1;X<TX;++X) Effect(Scene.art,Ground(X,TZ)-FVector2D(0,14),48);
if (Phase==1 && Spell.leap)
{
	for (int32 i=1;i<8;++i)
	{
		const auto Point=Origin+(Aim-Origin)*(i/8.)-FVector2D(0,55*FMath::Sin(i*PI/8.f));
		Diamond(L+Point.X*S,T+Point.Y*S,3*S,Brass);
	}
}
auto Pose=[&](int32 Cell,FVector2D P,float Size){
	Sprite(Poses,(Cell%4)*.25f+.002f,(Cell/4)*.25f+.002f,.246f,.244f,P.X-Size*.5f,P.Y-Size*.94f,Size,Size);
};
auto Chibi=[&](int32 Row,int32 Frame,FVector2D P,float Size){
	Sprite(CastSheet,Frame/3.f,Row*.25f+.004f,1.f/3,.24f,P.X-Size*.5f,P.Y-Size*.68f,Size,Size*.72f);
};
const float Impact=66+Spell.lv*10;
for (int32 Depth=-6;Depth<=6;++Depth)
for (const auto& FigureUnit:Board.units)
{
	if (FigureUnit.z-FigureUnit.x!=Depth) continue;
	const bool Main=FigureUnit.id==0;
	const bool Friend=FigureUnit.team==sf::Team::Player;
	const auto P=Ground(FigureUnit.x,FigureUnit.z);
	const auto ImpactHit=std::find_if(Hits.begin(),Hits.end(),[&](const sf::Hit& Ht){return Ht.unit==FigureUnit.id;});
	const bool Struck=ImpactHit!=Hits.end() && !ImpactHit->miss;
	const bool Helped=Struck && (ImpactHit->heal || ImpactHit->buff);
	const bool Pushed=FigureUnit.x!=Before.units[FigureUnit.id].x;
	const auto& Conditions=FigureUnit.st;
	Rhombus(P,22,FLinearColor(.008f,.006f,.012f,.56f));
	if (Main)
	{
		if (Hero==0 && (Cold || Storm)) Pose(Phase==0 ? 0 : Phase==2 ? 3 : Cold ? 1 : 2,P,88);
		else if (Hero==1 && Phase==1 && Spell.leap) Pose(5,(P+Aim)*.5-FVector2D(0,40),78);
		else if (Hero==1 && Phase==2 && Spell.leap) Pose(7,P,83);
		else if (Hero==1 && Phase==1 && Id=="rush") Pose(6,(P+Aim)*.5,87);
		else if (Hero==1 && Aid && Phase) Pose(4,P,82);
		else Chibi(Hero,Phase,P,119);
	}
	else if (Friend)
	{
		if (FigureUnit.cls=="knight") Pose(!FigureUnit.alive ? 12 : Phase!=2 ? 13 : Helped ? (ImpactHit->heal ? 14 : 15) : 13,P,69);
		else Chibi(FigureUnit.cls=="cleric" ? 2 : 0,Phase==2 && Helped ? 2 : 0,P,94);
	}
	else if (Phase==2 && Pushed) Pose(8,P,64);
	else if (Conditions.prison) Pose(9,P,68);
	else if (Conditions.burn) Pose(10,P,67);
	else if (Phase==2 && Struck && Storm) Pose(11,P,66);
	else Chibi(3,Struck && Id!="beacon" ? Phase : 0,P,Spell.chain || Spell.pierce ? 76 : 91);
	if (!Phase && Conditions.protect) Effect(61,P+FVector2D(21,-45),30);
	if (!Phase && Conditions.burn) Effect(0,P+FVector2D(21,-47),30);
	if (Phase==1 && Struck && Id!="beacon" && (FigureUnit.x!=TX || FigureUnit.z!=TZ))
		Effect(Helped && !Aid ? 50 : Scene.art,P+FVector2D(8,-51),44);
	if (Phase==2 && Struck)
	{
		const auto Mark=P+FVector2D(18,-58);
		if (Conditions.broken) Effect(39,Mark,34);
		else if (Conditions.slow) Effect(9,Mark,32);
		else if (Conditions.regen) Effect(51,Mark,31);
		else if (Helped || Conditions.protect || Conditions.shell || Conditions.barrier)
			Effect(ImpactHit->heal ? 50 : Scene.art,Mark,32);
		else if (Id=="detonate" || Id=="thermal") Effect(15,Mark,35);
	}
}
if (Phase==1 && Id!="firewall" && Id!="icewall")
{
	const bool Projectile=Id=="frost" || Id=="cinder" || Id=="shockwave" || Id=="rush";
	const auto Burst=Projectile ? (Aim+Origin)*.5-FVector2D(0,37) : Aim-FVector2D(0,Aid ? 73 : 46);
	Effect(Scene.art,Burst,Impact);
	if (Id=="leap" && Spell.lv>=2) Effect(Spell.lv==3 ? 44 : 41,Aim-FVector2D(0,7),50);
}
if (Phase==2 && Id=="beacon") Effect(10,Aim-FVector2D(0,48),91);
if (Phase==2 && (Id=="sentinel" || Id=="intercept" || Id=="iron")) Effect(Scene.art,Origin+FVector2D(35,-53),43);
if (!Phase && Id=="rebirth") Effect(74,Aim-FVector2D(0,51),43);
if (Id=="seraph") Label(TEXT("All living allies"),1356,266,23,Cream,true);
