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
	const FString Job = Knight ? TEXT("knight") : Id == TEXT("slam") ? TEXT("brute") : Id == TEXT("bomb") ? TEXT("goblin")
		: Enemy ? TEXT("hexer") : Friendly || School == TEXT("sunlance") ? TEXT("cleric")
		: Close || Ability.line || Ability.leap ? TEXT("knight") : TEXT("mage");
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
	Fx.Lv = Grand ? 3 : Lab.Rank;
	Fx.Aoe = Level.aoe >= 0 ? Level.aoe : Ability.aoe;
	Fx.Tx = sf::W / 2;
	Fx.Tz = sf::D / 2;
	Fx.Cx = School==TEXT("guard") ? Fx.Tx : Fx.Tx - (Close ? 1 : 3);
	Fx.Cz = Fx.Tz;
	Fx.CasterClass = ToF(Battle.units[Source].cls);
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
	SyncFields(false);
	const int32 Cells = sf::W * sf::D;
	if (Lab.Surface && FieldTarget.Num() == 3 * Cells)
	{
		for (int32 Z = Fx.Tz - 2; Z <= Fx.Tz + 2; ++Z)
			for (int32 X = Fx.Tx - 2; X <= Fx.Tx + 2; ++X)
				for (int32 Layer = 0; Layer < 3; ++Layer)
					FieldTarget[Layer * Cells + sf::Battle::Key(X,Z)] = Layer + 1 == Lab.Surface ? 1.f : 0.f;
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
	const float Length = SpellFX.Play(Fx, [this](int32 Index)
	{
		if (Index < 0 || Index >= Lab.Expected || Lab.Landed.Contains(Index)) ++Lab.Failures;
		Lab.Landed.Add(Index);
		++Lab.Hits;
		if (!Lab.Record && Lab.Capture && Lab.Hits == 1)
		{
			const FString File = FString::Printf(TEXT("Lab_%s_R%d_"), *Lab.Ids[Lab.Pick], Lab.Rank);
			After(.16f, [File] { FScreenshotRequest::RequestScreenshot(File + TEXT(".png"), false, true); });
		}
	});
	Lab.Peak = Lab.Frames = Lab.StageFrame = 0;
	Lab.MaxMs = Lab.SumMs = 0.;
	Lab.LastFrame = FPlatformTime::Seconds();
	Lab.Clock = 0.f;
	Lab.Duration = Length;
	Lab.Hold = Length + 1.6f;
	if (auto* Cam = CameraPawn())
	{
		Cam->FocusOn((Origin + Aim) * .5);
		if (Lab.Cinema && Fx.Lv == 3) Cam->FrameSkill(Origin + FVector(0,0,65), Aim + FVector(0,0,55), Length);
	}
}
