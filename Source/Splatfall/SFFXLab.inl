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
	if (FParse::Param(FCommandLine::Get(),TEXT("FXSquareFire")) && Requested.Equals(TEXT("fireball"),ESearchCase::IgnoreCase))
	{
		Lab.Cinema = false;
		Lab.Names[Lab.Pick] = TEXT("Fireball  3x3");
		if (auto* Cam = CameraPawn())
		{
			Cam->Zoom(FParse::Param(FCommandLine::Get(),TEXT("FXSquareViews")) ? .1f : .78f);
			Lab.Hold = .85f;
		}
	}
}

void ASFBattleManager::DrawSquare(float Peak)
{
	auto* Mesh = Lab.SquareTiles.Get();
	if (!Mesh || !Lab.SquareBoard) return;
	for (int32 I=0; I<Lab.SquareCells.Num(); ++I)
	{
		const auto& Cell = Lab.SquareCells[I];
		const auto& Tile = Lab.SquareBoard->tiles[Cell.z][Cell.x];
		Mesh->SetCustomDataValue(I,0,Lab.SquareHit ? 0.f : 1.f);
		Mesh->SetCustomDataValue(I,1,Lab.Ignites.Contains(sf::Battle::Key(Cell.x,Cell.z)) ? 1.f : 0.f);
		Mesh->SetCustomDataValue(I,2,Tile.field==sf::Field::Fire ? float(Tile.fieldTurns) : 0.f);
		Mesh->SetCustomDataValue(I,3,Peak);
	}
	Mesh->MarkRenderStateDirty();
}

void ASFBattleManager::AgeSquare()
{
	if (!Lab.SquareBoard || !Lab.SquareHit || Lab.SquareAge>=2) return;
	Lab.SquareBoard->AgeFields();
	++Lab.SquareAge;
	Lab.Names[Lab.Pick] = Lab.SquareAge==2 ? TEXT("Fireball  |  Clear") : TEXT("Fireball  |  N  Next turn  (1)");
	DrawSquare(0.f);
	UE_LOG(LogTemp,Display,TEXT("SquareFire turns remaining %d"),2-Lab.SquareAge);
	if (Lab.SquareAge==2 && Lab.SquareTiles.IsValid()) Lab.SquareTiles->ClearInstances();
}

void ASFBattleManager::TickLab(float Dt)
{
	if (Lab.Playing)
	{
		Lab.Clock += Dt;
		if (Lab.SquareBoard && Lab.SquareHit && Lab.SquareAge==0)
			DrawSquare(FMath::Clamp((1.4f-Lab.Clock)/.3f,0.f,1.f));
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
	if (Lab.SquareBoard && Lab.SquareHit)
	{
		auto* PC = GetWorld()->GetFirstPlayerController();
		if ((PC && PC->WasInputKeyJustPressed(EKeys::N)) ||
			(Lab.Record && Lab.Clock > 2.f+.55f*Lab.SquareAge)) AgeSquare();
	}
	Lab.Hold -= Dt;
	if (Lab.Hold > 0.f || !SpellFX.IsIdle()) return;
	if (Lab.Playing)
	{
		Lab.Playing = false;
		if (Lab.Hits != Lab.Expected && !Lab.Exit) ++Lab.Failures;
		if (Lab.SquareBoard && !Lab.Exit && Lab.Runs<8 && FParse::Param(FCommandLine::Get(),TEXT("FXSquareViews")))
		{
			if (auto* Cam = CameraPawn())
			{
				Cam->RotateStep(1);
				if (Lab.Runs==4) Cam->Zoom(10.f);
			}
			Lab.Queue = true;
			Lab.Hold = .9f;
			return;
		}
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
		if (Lab.SquareTiles.IsValid()) Lab.SquareTiles->DestroyComponent();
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
	const bool Square = Id==TEXT("fireball") && FParse::Param(FCommandLine::Get(),TEXT("FXSquareFire"));
	if (Lab.SquareTiles.IsValid()) Lab.SquareTiles->ClearInstances();
	Lab.SquareBoard.Reset();
	Lab.SquareCells.Reset();
	Lab.Ignites.Reset();
	Lab.SquareHit = false;
	Lab.SquareAge = 0;
	const auto& Ability = sf::Abilities().find(TCHAR_TO_UTF8(*Id))->second;
	const auto& Level = Ability.levels[Lab.Rank - 1];
	const FString School = ToF(sf::ElementFX(TCHAR_TO_UTF8(*Id)));
	const bool Knight = School==TEXT("guard") || School==TEXT("runeblade");
	const bool Friendly = School==TEXT("guard") || School == TEXT("renewal") || School == TEXT("sanctuary");
	const bool Close = School==TEXT("runeblade") || Id == TEXT("attack") || Id == TEXT("slam");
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
	Fx.Id = ToF(sf::ElementFX(TCHAR_TO_UTF8(*Id)));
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
	SyncFields(false);
	const int32 Cells = sf::W * sf::D;
	if (Lab.Surface && FieldTarget.Num() == 3 * Cells)
	{
		for (int32 Z = Fx.Tz - 2; Z <= Fx.Tz + 2; ++Z)
			for (int32 X = Fx.Tx - 2; X <= Fx.Tx + 2; ++X)
				for (int32 Layer = 0; Layer < 3; ++Layer)
					FieldTarget[Layer * Cells + sf::Battle::Key(X,Z)] = Layer + 1 == Lab.Surface ? 1.f : 0.f;
	}
	if (Square)
	{
		Lab.Names[Lab.Pick] = TEXT("Fireball  3x3");
		Lab.SquareBoard = MakeShared<sf::Battle>(Battle);
		// Suppress unrelated background field splats only during the isolated preview.
		for (float& Strength : FieldTarget) Strength = 0.f;
		Lab.SquareBoard->units.clear();
		if (!Lab.SquareTiles.IsValid())
		{
			auto* Mesh = NewObject<UInstancedStaticMeshComponent>(this);
			Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Plane.Plane")));
			auto* Mat = LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Splatfall/VFX/Fireball/M_VFX_FireballTile1.M_VFX_FireballTile1"));
			if (!Mat) ++Lab.Failures;
			Mesh->SetMaterial(0,Mat);
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Mesh->SetCastShadow(false);
			Mesh->SetNumCustomDataFloats(4);
			Mesh->RegisterComponent();
			Lab.SquareTiles = Mesh;
		}
		Fx.AoeTiles.Reset();
		for (int32 Z=Fx.Tz-1; Z<=Fx.Tz+1; ++Z)
			for (int32 X=Fx.Tx-1; X<=Fx.Tx+1; ++X)
			{
				if (!sf::Battle::InBounds(X,Z)) continue;
				Lab.SquareCells.Add(sf::Step{X,Z});
				Fx.AoeTiles.Add(FVector3f(TileTop(X,Z)/100.));
				auto& Tile = Lab.SquareBoard->tiles[Z][X];
				if (Lab.Surface)
				{
					Tile.field = Lab.Surface==1 ? sf::Field::Fire : Lab.Surface==2 ? sf::Field::Ice : sf::Field::Holy;
					Tile.fieldTurns = 2;
				}
				// The preview mesh owns this cell through impact and both turns.
				const FTransform Pose(FRotator::ZeroRotator,TileTop(X,Z)+FVector(0,0,1),FVector(.98f*TileSize/100.f));
				Lab.SquareTiles->AddInstance(Pose,true);
			}
		sf::Battle Prediction = *Lab.SquareBoard;
		for (const auto& Cell : Lab.SquareCells)
		{
			Prediction.Paint(Cell.x,Cell.z,sf::Field::Fire,2,2,sf::Team::Player);
			if (Prediction.FieldAt(Cell.x,Cell.z)==sf::Field::Fire)
				Lab.Ignites.Add(sf::Battle::Key(Cell.x,Cell.z));
		}
		DrawSquare(0.f);
		UE_LOG(LogTemp,Display,TEXT("SquareFire cells=%d eligible=%d"),Lab.SquareCells.Num(),Lab.Ignites.Num());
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
	const float Length = Square ? SpellFX.SquareFire(Fx,TileSize,OnHit,[this] {
		if (Lab.Exit || !Lab.SquareBoard) return false;
		Lab.SquareHit = true;
		Lab.Names[Lab.Pick] = Lab.Ignites.Num() ? TEXT("Fireball  |  N  Next turn  (2)") : TEXT("Fireball  |  Clear");
		for (const auto& Cell : Lab.SquareCells)
			Lab.SquareBoard->Paint(Cell.x,Cell.z,sf::Field::Fire,2,2,sf::Team::Player);
		DrawSquare(1.f);
		return true;
	}) : SpellFX.Play(Fx,OnHit);
	if (Audio && !Lab.Auto) Audio->CastCue(Fx.Lv, Ability.leap || Ability.kind == sf::Kind::Phys || Ability.kind == sf::Kind::Thrown,
		Ability.kind == sf::Kind::Heal || Ability.kind == sf::Kind::Buff, SpellFX.LastChargeSeconds());
	Lab.Peak = Lab.Frames = Lab.StageFrame = 0;
	Lab.MaxMs = Lab.SumMs = 0.;
	Lab.LastFrame = FPlatformTime::Seconds();
	Lab.Clock = 0.f;
	Lab.Duration = Length;
	Lab.Hold = Length + 1.6f;
	if (auto* Cam = CameraPawn())
	{
		Cam->FocusOn((Origin + Aim) * .5);
		if (!Square && Lab.Cinema && Fx.Lv == 3) Cam->FrameSkill(Origin + FVector(0,0,65), Aim + FVector(0,0,55), Length);
	}
}
