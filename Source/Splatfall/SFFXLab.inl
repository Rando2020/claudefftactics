// Included by SFBattleManager.cpp only in development builds.
// Exercise the production timeline with visual stand-ins, never resolve a combat action.
void ASFBattleManager::OpenLab()
{
	if (UnitActors.Num() < 3 || Lab.Active) return;
	Lab = FLab();
	for (const auto& Pair : sf::Abilities())
	{
		if (Pair.second.levels.empty()) continue;
		Lab.Ids.Add(ToF(Pair.first));
		Lab.Names.Add(ToF(Pair.second.name));
		Lab.Ranks.Add(static_cast<int32>(Pair.second.levels.size()));
	}
	if (!Lab.Ids.Num()) return;
	FString Requested = TEXT("fireball");
	FParse::Value(FCommandLine::Get(), TEXT("FXSkill="), Requested);
	Lab.Auto = FParse::Param(FCommandLine::Get(), TEXT("FXSuite"));
	Lab.Capture = FParse::Param(FCommandLine::Get(), TEXT("FXCapture"));
	Lab.Record = FParse::Param(FCommandLine::Get(), TEXT("FXRecord"));
	Lab.Session = FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(10);
	FParse::Value(FCommandLine::Get(), TEXT("FXField="), Lab.Surface);
	FParse::Value(FCommandLine::Get(), TEXT("FXFormation="), Lab.Formation);
	Lab.Surface = FMath::Clamp(Lab.Surface, 0, 3);
	Lab.Formation = FMath::Clamp(Lab.Formation, 0, 2);
	Lab.Pick = Lab.Auto ? 0 : Lab.Ids.IndexOfByKey(Requested.ToLower());
	if (Lab.Pick < 0)
	{
		UE_LOG(LogTemp, Error, TEXT("FXLab unknown skill %s"), *Requested);
		Lab.Pick = 0;
		++Lab.Failures;
	}
	int32 RequestedRank = 3;
	FParse::Value(FCommandLine::Get(), TEXT("FXRank="), RequestedRank);
	Lab.Rank = Lab.Auto ? 1 : FMath::Clamp(RequestedRank, 1, Lab.Ranks[Lab.Pick]);
	Lab.NextPick = Lab.Pick;
	Lab.NextRank = Lab.Rank;
	for (const auto& ActorRef : UnitActors) Lab.Homes.Add(ActorRef->GetActorLocation());
	State = ESFState::Intro;
	BannerAge = 10.f;
	Lab.Active = Lab.Queue = true;
	Lab.Hold = .35f;
}

void ASFBattleManager::TickLab(float Dt)
{
	if (LabFireBoard && !bFireCasting && LabFireAge < sf::FIREBALL_TURNS)
	{
		auto* PC = GetWorld()->GetFirstPlayerController();
		if ((PC && PC->WasInputKeyJustPressed(EKeys::N)) || (Lab.Record && Lab.Clock >= 2.f + LabFireAge * .55f))
		{
			LabFireBoard->AgeFields();
			++LabFireAge;
			DrawFire();
		}
	}
	if (Lab.Playing)
	{
		Lab.Clock += Dt;
		Lab.Peak = FMath::Max(Lab.Peak, Splats ? Splats->Count() : 0);
		const double SampleTime = FPlatformTime::Seconds();
		const double Ms = (SampleTime - Lab.LastFrame) * 1000.;
		Lab.LastFrame = SampleTime;
		Lab.MaxMs = FMath::Max(Lab.MaxMs, Ms);
		Lab.SumMs += Ms;
		++Lab.Frames;
		if (Lab.Record && Lab.Clock < Lab.Duration + .4f && !FScreenshotRequest::IsScreenshotRequested())
		{
			const FString Image = FString::Printf(TEXT("FX_%s_%03d_%s_R%d_%04d.png"), *Lab.Session, Lab.Runs,
				*Lab.Ids[Lab.Pick], Lab.Rank, Lab.StageFrame++);
			FScreenshotRequest::RequestScreenshot(Image, false, false);
		}
	}
	Lab.Hold -= Dt;
	if (Lab.Hold > 0.f || !SpellFX.IsIdle()) return;
	if (Lab.Playing)
	{
		Lab.Playing = false;
		if (Lab.Hits != Lab.Expected) ++Lab.Failures;
		UE_LOG(LogTemp, Display, TEXT("FXLab %s rank=%d hits=%d/%d peakSplats=%d avgMs=%.2f maxMs=%.2f"), *Lab.Ids[Lab.Pick], Lab.Rank, Lab.Hits, Lab.Expected, Lab.Peak, Lab.SumMs / FMath::Max(1, Lab.Frames), Lab.MaxMs);
		if (Lab.Auto)
		{
			if (++Lab.Rank > Lab.Ranks[Lab.Pick]) { Lab.Rank = 1; ++Lab.Pick; }
			if (Lab.Pick == Lab.Ids.Num())
			{
				Lab.Auto = false;
				Lab.Pick = Lab.NextPick = 0;
				Lab.NextRank = 1;
				UE_LOG(LogTemp, Display, TEXT("FXLab suite complete casts=%d failures=%d"), Lab.Runs, Lab.Failures);
			}
			else Lab.Queue = true;
		}
		if (!Lab.Auto && FParse::Param(FCommandLine::Get(), TEXT("ExitAfterPreview")))
		{
			FPlatformMisc::RequestExitWithStatus(false, Lab.Failures ? 1 : 0);
			return;
		}
	}
	if (Lab.Exit)
	{
		for (int32 I = 0; I < UnitActors.Num(); ++I)
		{
			UnitActors[I]->SetActorLocation(Lab.Homes[I]);
			UnitActors[I]->SetFacing(Battle.units[I].fx, Battle.units[I].fz);
			UnitActors[I]->SetShown(false);
		}
		if (auto* Cam = CameraPawn()) Cam->FocusOn(FVector::ZeroVector);
		LabFireBoard.Reset();
		SyncFields(false);
		FieldStr = FieldTarget;
		bFieldsDirty = true;
		Lab = FLab();
		State = ESFState::Title;
		SceneAge = 0.f;
		return;
	}
	if (Lab.Queue || Lab.Loop)
	{
		if (!Lab.Auto) { Lab.Pick = Lab.NextPick; Lab.Rank = Lab.NextRank; }
		CastLab();
	}
}

void ASFBattleManager::CastLab()
{
	const FString& Id = Lab.Ids[Lab.Pick];
	const auto& Ability = sf::Abilities().find(TCHAR_TO_UTF8(*Id))->second;
	const auto& Level = Ability.levels[Lab.Rank - 1];
	const FString School = ToF(sf::ElementFX(TCHAR_TO_UTF8(*Id)));
	const bool Knight = Id==TEXT("anchorfall") || School==TEXT("guard") || School==TEXT("runeblade");
	const bool Friendly = School==TEXT("guard") || School == TEXT("renewal") || School == TEXT("sanctuary");
	const bool Close = Id==TEXT("anchorfall") || School==TEXT("runeblade") || Id == TEXT("attack") || Id == TEXT("slam");
	const bool Enemy = Id == TEXT("hex") || Id == TEXT("voidbolt") || Id == TEXT("bomb") || Id == TEXT("slam");
	FString Job = Knight ? TEXT("knight") : Id == TEXT("slam") ? TEXT("brute") : Id == TEXT("bomb") ? TEXT("goblin")
		: Enemy ? TEXT("hexer") : Friendly || School == TEXT("sunlance") ? TEXT("cleric")
		: Close || Ability.line || Ability.leap ? TEXT("knight") : TEXT("mage");
	// The school alone cannot distinguish Knight variants from Cleric finishers.
	for (const auto& Unit : Battle.units)
		if (std::find(Unit.spells.begin(),Unit.spells.end(),TCHAR_TO_UTF8(*Id))!=Unit.spells.end())
		{ Job=ToF(Unit.cls); break; }
	int32 Source = 0;
	for (int32 I = 0; I < UnitActors.Num(); ++I)
	{
		UnitActors[I]->SetShown(false);
		if (ToF(Battle.units[I].cls) == Job) Source = I;
	}
	FSFFxCast Fx;
	Fx.Id = (Id==TEXT("anchorfall") || Id==TEXT("stormdebt") || Id==TEXT("sunthread")) ? Id : School;
	if (sf::Battlefield(TCHAR_TO_UTF8(*Id))) Fx.Art = Id;
	const bool Grand = sf::Ultimate(TCHAR_TO_UTF8(*Id));
	if (Grand) Fx.Art = Id;
	if (School==TEXT("runeblade")) Fx.Art = Lab.Rank==2 ? TEXT("frostedge") : TEXT("flameedge");
	Fx.Lv = Lab.Rank;
	Fx.Aoe = Level.aoe >= 0 ? Level.aoe : Ability.aoe;
	Fx.Tx = sf::W / 2;
	Fx.Tz = sf::D / 2;
	Fx.Cx = School==TEXT("guard") ? Fx.Tx : Fx.Tx - (Close ? 1 : 3);
	Fx.Cz = Fx.Tz;
	Fx.CasterClass = Job;
	auto* CasterActor = UnitActors[Source].Get();
	const FVector Origin = TileTop(Fx.Cx, Fx.Cz), Aim = TileTop(Fx.Tx, Fx.Tz);
	CasterActor->SetActorLocation(Origin);
	CasterActor->SetFacing(1, 0);
	CasterActor->SetShown(true);
	Fx.CasterFeet = FVector3f(Origin / 100.);
	Fx.CasterH = CasterActor->GetHeight() / 100.f;
	Fx.Target = FVector3f(Aim / 100.);
	Fx.AoeTiles.Add(Fx.Target);
	for (int32 Z = 0; Z < sf::D; ++Z)
		for (int32 X = 0; X < sf::W; ++X)
		{
			const int32 Dist = FMath::Abs(X - Fx.Tx) + FMath::Abs(Z - Fx.Tz);
			if (Dist > 0 && Dist <= Fx.Aoe) Fx.AoeTiles.Add(FVector3f(TileTop(X,Z) / 100.));
			if (Level.pillars && Dist == 1 && !Battle.tiles[Z][X].water) Fx.PillarTiles.Add(FVector3f(TileTop(X,Z) / 100.));
		}
	if (Id == TEXT("icewall") || Id == TEXT("firewall") || Id == TEXT("conduction"))
		for (int32 Offset : {-1,1}) Fx.AoeTiles.Add(FVector3f(TileTop(Fx.Tx,Fx.Tz+Offset) / 100.));
	if (Ability.line)
		for (int32 X = Fx.Cx + 1; X <= Fx.Tx; ++X)
		{
			Fx.LineCoords.Add(FIntPoint(X, Fx.Tz));
			Fx.LineTiles.Add(FVector3f(TileTop(X,Fx.Tz) / 100.));
		}
	LabFireBoard.Reset();
	SyncFields(false);
	const int32 Cells = sf::W * sf::D;
	if (Lab.Surface && FieldTarget.Num() == 3 * Cells)
	{
		for (int32 Z = Fx.Tz - 2; Z <= Fx.Tz + 2; ++Z)
			for (int32 X = Fx.Tx - 2; X <= Fx.Tx + 2; ++X)
				for (int32 Layer = 0; Layer < 3; ++Layer)
					FieldTarget[Layer * Cells + sf::Battle::Key(X,Z)] = Layer + 1 == Lab.Surface ? 1.f : 0.f;
	}
	StormRoute.Reset();
	bIceRoute = Id == TEXT("frost");
	if (bIceRoute)
		for (int32 J=0; J<=Level.pierce && Fx.Tx+J<sf::W; ++J)
		{
			Fx.LineCoords.Add(FIntPoint(Fx.Tx+J,Fx.Tz));
			Fx.LineTiles.Add(FVector3f(TileTop(Fx.Tx+J,Fx.Tz)/100.));
		}
	const bool Fireball = Id == TEXT("fireball");
	if (Fireball)
	{
		LabFireBoard = MakeShared<sf::Battle>(Battle);
		LabFireBoard->units.clear();
		LabFireAge = 0;
		const auto Spell = Battle.AbFor(Battle.units[Source], "fireball");
		const auto Area = Battle.AoeTiles(Spell,Fx.Tx,Fx.Tz);
		for (const auto& Cell : Area)
		{
			auto& Tile = LabFireBoard->tiles[Cell.z][Cell.x];
			if (Lab.Surface) Tile.field = Lab.Surface == 1 ? sf::Field::Fire : Lab.Surface == 2 ? sf::Field::Ice : sf::Field::Holy;
		}
		for (float& Strength : FieldTarget) Strength = 0.f;
		bFireCasting = true;
		PreviewFire(*LabFireBoard,Area);
	}
	FieldStr = FieldTarget;
	bFieldsDirty = true;
	const bool Cluster = Lab.Formation == 2 && Fx.Aoe > 0 && !Ability.leap && Id != TEXT("slam");
	const int32 CountWanted = Lab.Formation == 1 ? 1 : Cluster ? 4 : 1 + Level.chain + Level.pierce;
	const int32 Wanted = School==TEXT("guard") ? (Cluster ? 3 : 1) : (Id == TEXT("icewall") || Id == TEXT("beacon")) ? 0 : FMath::Min(UnitActors.Num() - 1, CountWanted);
	if (School==TEXT("guard"))
	{
		auto& Self = Fx.Hits.AddDefaulted_GetRef();
		Self.Unit=Source;
		Self.Tx=Fx.Tx; Self.Tz=Fx.Tz;
		Self.Feet=Fx.CasterFeet;
		Self.H=Fx.CasterH;
	}
	for (int32 Pass = 0; Pass < 2 && Fx.Hits.Num() < Wanted; ++Pass)
		for (int32 I = 0; I < UnitActors.Num() && Fx.Hits.Num() < Wanted; ++I)
		{
			const bool PreferParty = Friendly || Enemy;
			const bool IsParty = Battle.units[I].team == sf::Team::Player;
			if (I == Source || IsParty != (Pass == 0 ? PreferParty : !PreferParty)) continue;
			const int32 J = Fx.Hits.Num();
			const int32 X = Fx.Tx + (Cluster ? (J == 1 ? 1 : 0) : Ability.leap ? 1 : Level.pierce ? J : J % 2);
			const int32 Z = Fx.Tz + (Cluster ? (J == 2 ? 1 : J == 3 ? -1 : 0) : Level.chain ? J / 2 : 0);
			if (!sf::Battle::InBounds(X,Z)) continue;
			auto& H = Fx.Hits.AddDefaulted_GetRef();
			H.Unit = I;
			H.Tx = X;
			H.Tz = Z;
			H.Feet = FVector3f(TileTop(X,Z) / 100.);
			H.H = UnitActors[I]->GetHeight() / 100.f;
			UnitActors[I]->SetActorLocation(TileTop(X,Z));
			UnitActors[I]->SetFacing(-1,0);
			UnitActors[I]->SetShown(true);
		}
	Lab.Queue = false;
	Lab.Playing = true;
	Lab.Hits = 0;
	Lab.Landed.Reset();
	Lab.Expected = Fx.Hits.Num();
	if (Lab.Expected != Wanted) ++Lab.Failures;
	++Lab.Runs;
	if (Id == TEXT("slam"))
	{
		Fx.Target = Fx.CasterFeet;
		Fx.AoeTiles.Reset();
		for (int32 X = -1; X <= 1; ++X)
			for (int32 Z = -1; Z <= 1; ++Z)
				if (FMath::Abs(X) + FMath::Abs(Z) <= 1)
					Fx.AoeTiles.Add(FVector3f(TileTop(Fx.Cx+X,Fx.Cz+Z) / 100.));
		CasterActor->Leap(Origin, .35f, 55.f);
	}
	else if (Ability.leap) CasterActor->Leap(Aim);
	else if (Close || Ability.line || Id == TEXT("bomb")) CasterActor->Lunge(Aim);
	else CasterActor->Cast(.8f, Fx.Lv == 3);
	if (Audio && !Lab.Auto) Audio->CastCue(Fx.Lv, Ability.leap || Ability.kind == sf::Kind::Phys || Ability.kind == sf::Kind::Thrown,
		Ability.kind == sf::Kind::Heal || Ability.kind == sf::Kind::Buff);
	if (!Wanted && Lab.Capture && !Lab.Record)
	{
		const FString File = FString::Printf(TEXT("Lab_%s_R%d_"), *Id, Lab.Rank);
		After(.6f,[File]{ FScreenshotRequest::RequestScreenshot(File + TEXT(".png"),false,true); });
	}
	SpellFX.RankSeal(Fx,Id);
	auto ImpactOnce = [this, Id, Job, Rank=Fx.Lv, Played=MakeShared<bool>(false)] {
		if (!Lab.Auto && !*Played && Audio) { *Played=true; Audio->SpellImpact(Id,Job,Rank); }
	};
	if (!Lab.Expected && !Lab.Auto) After(.4f,ImpactOnce);
	auto OnHit = [this,ImpactOnce](int32 Index)
	{
		if (Index < 0 || Index >= Lab.Expected || Lab.Landed.Contains(Index)) ++Lab.Failures;
		Lab.Landed.Add(Index);
		++Lab.Hits;
		ImpactOnce();
		if (!Lab.Record && Lab.Capture && Lab.Hits == 1)
		{
			const FString File = FString::Printf(TEXT("Lab_%s_R%d_"), *Lab.Ids[Lab.Pick], Lab.Rank);
			After(.16f, [File] { FScreenshotRequest::RequestScreenshot(File + TEXT(".png"), false, true); });
		}
	};
	const bool Storm = bIceRoute || Id == TEXT("chain");
	StormRoute = bIceRoute ? Fx.LineCoords : TArray<FIntPoint>();
	if (Id == TEXT("chain"))
		for (const auto& H : Fx.Hits) StormRoute.Add(FIntPoint(H.Tx,H.Tz));
	const float Length = Fireball ? SpellFX.SquareFire(Fx,TileSize,OnHit,[this] {
		for (int32 Key : FireArea)
		{
			const int32 X = Key % sf::W, Z = Key / sf::W;
			LabFireBoard->Paint(X,Z,sf::Field::Fire,sf::FIREBALL_TURNS,2,sf::Team::Player);
			LabFireBoard->tiles[Z][X].fireball = LabFireBoard->FieldAt(X,Z) == sf::Field::Fire;
		}
		LandFire();
		return true;
	}) : Storm ? SpellFX.Storm(Fx,TileSize,OnHit,[this] {
		if (bIceRoute)
			for (auto Cell : StormRoute)
			{
				const int32 K = sf::Battle::Key(Cell.X,Cell.Y);
				if (FieldTarget.IsValidIndex(sf::W*sf::D+K))
					FieldTarget[sf::W*sf::D+K] = 1.f;
			}
		StormRoute.Reset();
		bFieldsDirty = true;
	}) : SpellFX.Play(Fx,OnHit);
	Lab.Peak = Lab.Frames = Lab.StageFrame = 0;
	Lab.MaxMs = Lab.SumMs = 0.;
	Lab.LastFrame = FPlatformTime::Seconds();
	Lab.Clock = 0.f;
	Lab.Duration = Fireball ? 2.55f : Length;
	Lab.Hold = Length + 1.6f;
	if (auto* Cam = CameraPawn())
	{
		Cam->FocusOn((Origin + Aim) * .5);
		if (!Fireball && Lab.Cinema && Fx.Lv == 3) Cam->FrameSkill(Origin + FVector(0,0,65), Aim + FVector(0,0,55), Length);
	}
}

// Development-only fixture. Use normal targeting and combat resolution without saving a campaign.
void ASFBattleManager::TestCombatStorm()
{
	const bool Water = FParse::Param(FCommandLine::Get(),TEXT("StormWater"));
	Battle.rng.seed(42);
	Active = 1;
	auto Place = [this](int32 I,int32 X,int32 Z) {
		auto& U = Battle.units[I];
		U.x = X;
		U.z = Z;
		U.hp = U.hpMax = 150;
		UnitActors[I]->SetActorLocation(TileTop(X,Z));
		UnitActors[I]->SetFacing(I==Active ? 1 : -1,0);
	};
	const int32 X = Water ? 7 : 4, Z = Water ? 3 : 9;
	Place(Active,X-2,Z);
	Place(3,5,9);
	Place(4,9,9);
	Place(5,9,7);
	for (auto& A : UnitActors) A->SetShown(true);
	if (auto* Cam = CameraPawn()) Cam->FocusOn(TileTop(X,Z));
	Battle.units[Active].job.learned["frost"] = 3;
	BeginTarget("frost",3);
	auto Shot = [](const TCHAR* File) {
		if (FParse::Param(FCommandLine::Get(),TEXT("FXCapture")))
			FScreenshotRequest::RequestScreenshot(FString(File),false,false);
	};
	After(.85f,[=,this] { HoverTile(X,Z); Shot(Water ? TEXT("WaterAim.png") : TEXT("FrostAim.png")); });
	After(1.2f,[=,this] {
		HoverTile(X,Z);
		const bool Aim = StormRoute.Num()==3 && (Water ? !Preview.bValid : Preview.Target==3);
		ClickTile(X,Z);
		After(.56f,[=] { Shot(Water ? TEXT("WaterFlight.png") : TEXT("FrostFlight.png")); });
		After(.86f,[=] { Shot(Water ? TEXT("WaterBurst.png") : TEXT("FrostBurst.png")); });
		After(1.65f,[=,this] {
			auto& Mage = Battle.units[Active];
			Battle.EndTurn(Mage,false,true);
			bool Frozen = Aim && StormRoute.IsEmpty();
			for (int32 J=0; J<3; ++J)
				Frozen &= Battle.tiles[Z][X+J].fieldTurns==sf::ICE_TURNS && Battle.FieldAt(X+J,Z)==sf::Field::Ice && !Battle.tiles[Z][X+J].blocked;
			if (Water)
			{
				Shot(TEXT("WaterCrossing.png"));
				After(.4f,[=,this] {
					for (int32 I=0; I<sf::ICE_TURNS; ++I) Battle.AgeFields();
					SyncFields(false);
					const bool Pass = Frozen && Battle.tiles[Z][X].blocked && Battle.tiles[Z][X+2].blocked;
					UE_LOG(LogTemp,Display,TEXT("StormCombat water aim=%d frozen=%d passed=%d"),Aim,Frozen,Pass);
					After(.4f,[Pass] { FPlatformMisc::RequestExitWithStatus(false,Pass ? 0 : 1); });
				});
				return;
			}
			bActed = false;
			BeginTarget("chain",1);
			HoverTile(5,9);
			const bool Relay = StormRoute == TArray<FIntPoint>{{5,9},{9,9},{9,7}};
			Shot(TEXT("ChainAim.png"));
			After(.8f,[=,this] {
				HoverTile(5,9);
				ClickTile(5,9);
				After(.52f,[Shot] { Shot(TEXT("ChainFirst.png")); });
				After(.76f,[Shot] { Shot(TEXT("ChainRelay.png")); });
				After(1.45f,[=,this] {
					Shot(TEXT("ChainCharged.png"));
					bool Pass = Frozen && Relay && StormRoute.IsEmpty();
					for (int I=3; I<=5; ++I) Pass &= Battle.units[I].st.charged==2 && Battle.units[I].hp<150;
					UE_LOG(LogTemp,Display,TEXT("StormCombat aim=%d frozen=%d relay=%d charged=%d/%d/%d passed=%d"),
						Aim,Frozen,Relay,Battle.units[3].st.charged,Battle.units[4].st.charged,Battle.units[5].st.charged,Pass);
					After(.3f,[Pass] { FPlatformMisc::RequestExitWithStatus(false,Pass ? 0 : 1); });
				});
			});
		});
	});
}

void ASFBattleManager::TestCombatFireball()
{
	Battle.rng.seed(42);
	Active = 1;
	auto Place = [this](int32 Index, int32 X, int32 Z) {
		auto& Unit = Battle.units[Index];
		Unit.x = X;
		Unit.z = Z;
		UnitActors[Index]->SetActorLocation(TileTop(X,Z));
		UnitActors[Index]->SetFacing(Index == Active ? 1 : -1,0);
	};
	Place(Active,2,9);
	Place(3,4,10);
	Place(4,6,8);
	Place(5,5,9);
	for (auto& ActorRef : UnitActors) ActorRef->SetShown(true);
	if (auto* Cam = CameraPawn()) Cam->FocusOn(TileTop(4,9));
	const int32 Before = Battle.units[Active].mp;
	BeginTarget("fireball",1);
	HoverTile(5,9);
	const bool Aim = FireArea.Num() == 9 && FireNotches.Num() == 9 && Preview.Others == 2;
	auto Shot = [](const TCHAR* File) {
		if (FParse::Param(FCommandLine::Get(),TEXT("FXCapture")))
			FScreenshotRequest::RequestScreenshot(FString(File),false,false);
	};
	After(.85f,[this,Shot] { HoverTile(5,9); Shot(TEXT("Combat_Aim.png")); });
	After(1.2f,[this,Before,Aim,Shot] {
		HoverTile(5,9);
		ClickTile(5,9);
		const bool CastOK = Aim && bFireCasting && Battle.units[Active].mp == Before - 10;
		After(.95f,[Shot] { Shot(TEXT("Combat_Flight.png")); });
		After(1.20f,[Shot] { Shot(TEXT("Combat_Impact.png")); });
		const auto Two = MakeShared<bool>(false);
		After(1.65f,[this,Shot,Two] {
			Battle.EndTurn(Battle.units[Active],false,true);
			SyncFields(false);
			*Two = Battle.tiles[9][5].fieldTurns == 2 && FireTiles.IsValid() && FireTiles->GetInstanceCount() == 9;
			Shot(TEXT("Combat_Two.png"));
		});
		After(2.1f,[this,Shot] {
			Battle.EndTurn(Battle.units[3],false,false);
			SyncFields(false);
			Shot(TEXT("Combat_One.png"));
		});
		After(2.6f,[this,Shot,CastOK,Two] {
			const bool One = Battle.tiles[9][5].fieldTurns == 1 && FireTiles.IsValid() && FireTiles->GetInstanceCount() == 9;
			Battle.EndTurn(Battle.units[4],false,false);
			SyncFields(false);
			Shot(TEXT("Combat_Expired.png"));
			const bool Pass = CastOK && *Two && One && !bFireCasting && Battle.FieldAt(5,9) == sf::Field::None &&
				FireTiles->GetInstanceCount() == 0 && Results.Dealt > 0;
			UE_LOG(LogTemp,Display,TEXT("FireballCombat cast=%d twoTurns=%d oneTurn=%d damage=%d passed=%d"),int32(CastOK),int32(*Two),int32(One),Results.Dealt,int32(Pass));
			After(.3f,[Pass] { FPlatformMisc::RequestExitWithStatus(false,Pass ? 0 : 1); });
		});
	});
}
