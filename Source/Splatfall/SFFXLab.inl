// Included by SFBattleManager.cpp only in development builds.
// Exercise the production timeline with visual stand-ins, never resolve a combat action.
void ASFBattleManager::OpenLab()
{
	if (UnitActors.Num() < 3 || Lab.Active) return;
	Lab = FLab();
	FString RequestedLook;
	if (FParse::Value(FCommandLine::Get(),TEXT("FXLook="),RequestedLook))
		for (int32 I=0;I<=int32(ESFLook::Studio);++I)
			if (RequestedLook.Equals(SFLookName(ESFLook(I)),ESearchCase::IgnoreCase)) Lab.NextLook=ESFLook(I);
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
		UE_LOG(LogTemp, Display, TEXT("FXLab %s rank=%d hits=%d/%d peakSplats=%d avgMs=%.2f maxMs=%.2f look=%s packages=%d"), *Lab.Ids[Lab.Pick], Lab.Rank, Lab.Hits, Lab.Expected, Lab.Peak, Lab.SumMs / FMath::Max(1, Lab.Frames), Lab.MaxMs, SFLookName(SpellFX.Look), Lab.StudioPackages);
		if (!Lab.Auto && !Lab.Exit && Lab.Runs<4 && FParse::Param(FCommandLine::Get(),TEXT("FXHolyReview")))
		{
			const TCHAR* Sequence[]={TEXT("renewal"),TEXT("sanctuary"),TEXT("sunlance"),TEXT("judgment")};
			const int32 Next=Lab.Ids.IndexOfByKey(FString(Sequence[Lab.Runs]));
			if(Next!=INDEX_NONE){Lab.NextPick=Next;Lab.NextRank=Lab.Ranks[Next];Lab.Queue=true;return;}
			++Lab.Failures;
		}
		if (Lab.Auto)
		{
			if (FParse::Param(FCommandLine::Get(), TEXT("FXAllLooks")))
			{
				const FString& Skill = Lab.Ids[Lab.Pick];
				const ESFLook Last = Skill==TEXT("fireball") || Skill==TEXT("frost") ? ESFLook::Studio : ESFLook::Unreal;
				if (Lab.Look < Last)
				{
					Lab.NextLook = ESFLook(int32(Lab.Look)+1);
					Lab.Queue = true;
					return;
				}
				Lab.NextLook = ESFLook::Hybrid;
			}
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
		if (Lab.SquareTiles.IsValid()) Lab.SquareTiles->DestroyComponent();
		SpellFX.Look = ESFLook::Hybrid;
		Lab = FLab();
		State = ESFState::Title;
		SceneAge = 0.f;
		return;
	}
	if (!Lab.Browsing && (Lab.Queue || Lab.Loop))
	{
		if (!Lab.Auto) { Lab.Pick = Lab.NextPick; Lab.Rank = Lab.NextRank; }
		CastLab();
	}
}

void ASFBattleManager::CastLab()
{
	if(Splats) Splats->ClearPreview();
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
	if (Fx.WhiteMagic() || sf::Battlefield(TCHAR_TO_UTF8(*Id))) Fx.Art = Id;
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
	FireArea.Reset();
	FireNotches.Reset();
	bFireCasting=false;
	FirePeak=0.f;
	SyncFields(false);
	const int32 Cells = sf::W * sf::D;
	if(!Lab.Surface && (Id==TEXT("chain") || Id==TEXT("frost") || Fx.WhiteMagic()))
		for(float& Strength:FieldTarget) Strength=0.f;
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
	const bool Fireball = !Square && Id == TEXT("fireball");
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
	const bool Cluster = (Lab.Formation == 2 || (Lab.Formation==0 && Id==TEXT("judgment"))) && Fx.Aoe > 0 && !Ability.leap && Id != TEXT("slam");
	const bool WindLine = Id == TEXT("windpiercer");
	const int32 CountWanted = Lab.Formation == 1 ? 1 : WindLine ? 3 : Cluster ? 4 : 1 + Level.chain + Level.pierce;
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
			static const FIntPoint Relay[] = {{0,0},{2,0},{3,2},{1,3},{-1,2}};
			const bool Spread=Id==TEXT("chain") && !Cluster && J<int32(UE_ARRAY_COUNT(Relay));
			const int32 X = WindLine ? Fx.Tx - (Wanted-1-J) : Fx.Tx + (Spread ? Relay[J].X : Cluster ? (J == 1 ? 1 : 0) : Ability.leap ? 1 : Level.pierce ? J : J % 2);
			const int32 Z = Fx.Tz + (Spread ? Relay[J].Y : Cluster ? (J == 2 ? 1 : J == 3 ? -1 : 0) : Level.chain ? J / 2 : 0);
			if (!sf::Battle::InBounds(X,Z)) continue;
			auto& H = Fx.Hits.AddDefaulted_GetRef();
			H.Unit = I;
			H.bHeal = School==TEXT("renewal") || ((Id==TEXT("radiance") || Id==TEXT("trinity")) && IsParty);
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
	else if (Job == TEXT("ranger") || Close || Ability.line || Id == TEXT("bomb")) CasterActor->Lunge(Aim);
	else CasterActor->Cast(.8f, Fx.Lv == 3);
	if (!Wanted && Lab.Capture && !Lab.Record)
	{
		const FString File = FString::Printf(TEXT("Lab_%s_R%d_"), *Id, Lab.Rank);
		After(.6f,[File]{ FScreenshotRequest::RequestScreenshot(File + TEXT(".png"),false,true); });
	}
	// Change styles only at cast boundaries. The same target list and callbacks serve every look.
	if (Lab.NextLook==ESFLook::Studio && Id!=TEXT("fireball") && Id!=TEXT("frost"))
		Lab.NextLook=ESFLook::Hybrid;
	SpellFX.Look=Lab.Look=Lab.NextLook;
	Lab.StudioPackages = SpellFX.PrepareCastEffects(Fx,Id,TileSize);
	if (Lab.Look==ESFLook::Studio && !Lab.StudioPackages) SpellFX.Look=ESFLook::Hybrid;
	UE_LOG(LogTemp,Display,TEXT("FXLook %s %s %d"),SFLookName(SpellFX.Look),*Id,Fx.Lv);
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
	WhiteTiles.Reset();
	if (Fx.WhiteMagic())
	{
		WhiteColor = Fx.WhiteTint();
		if (Id==TEXT("sanctuary") || Id==TEXT("hallow") || Id==TEXT("haven") || Id==TEXT("celestial"))
			WhiteTiles = Fx.AoeTiles;
		else
		{
			for (const auto& H : Fx.Hits) WhiteTiles.Add(H.Feet);
			Fx.AoeTiles = WhiteTiles;
		}
	}
		const float Length = Square ? SpellFX.SquareFire(Fx,TileSize,OnHit,[this] {
		if (Lab.Exit || !Lab.SquareBoard) return false;
		Lab.SquareHit = true;
		Lab.Names[Lab.Pick] = Lab.Ignites.Num() ? TEXT("Fireball  |  N  Next turn  (2)") : TEXT("Fireball  |  Clear");
		for (const auto& Cell : Lab.SquareCells)
			Lab.SquareBoard->Paint(Cell.x,Cell.z,sf::Field::Fire,2,2,sf::Team::Player);
		DrawSquare(1.f);
		return true;
	}) : Fireball ? SpellFX.SquareFire(Fx,TileSize,OnHit,[this] {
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
	}) : Fx.WhiteMagic() ? SpellFX.White(Fx,TileSize,OnHit,[this,Id] {
		const bool Bless = Id==TEXT("sanctuary") || Id==TEXT("hallow") || Id==TEXT("haven") || Id==TEXT("celestial");
		const bool Quench = Id==TEXT("renewal") || Id==TEXT("sunthread");
		const int32 N = sf::W*sf::D;
		if (FieldTarget.Num()==3*N && (Bless || Quench || Id==TEXT("sunlance")))
			for (int32 Z=0; Z<sf::D; ++Z)
				for (int32 X=0; X<sf::W; ++X)
				{
					const int32 K = sf::Battle::Key(X,Z);
					if (!Bless && FieldTarget[K]<=0.f) continue;
					if (!WhiteTiles.Contains(FVector3f(TileTop(X,Z)/100.))) continue;
					FieldTarget[K] = FieldTarget[N+K] = 0.f;
					FieldTarget[2*N+K] = Quench ? 0.f : 1.f;
					bFieldsDirty = true;
				}
		WhiteTiles.Reset();
	}) : Id == TEXT("downpour") ? RainOver(Fx,OnHit) : SpellFX.Play(Fx,OnHit);
	if (Audio && !Lab.Auto) Audio->CastCue(Id, Job, Fx.Lv, Ability.leap || Ability.kind == sf::Kind::Phys || Ability.kind == sf::Kind::Thrown,
		Ability.kind == sf::Kind::Heal || Ability.kind == sf::Kind::Buff, SpellFX.LastChargeSeconds());
	Lab.Peak = Lab.Frames = Lab.StageFrame = 0;
	Lab.MaxMs = Lab.SumMs = 0.;
	Lab.LastFrame = FPlatformTime::Seconds();
	Lab.Clock = 0.f;
	Lab.Duration = Fireball ? 2.55f : Fx.WhiteMagic() ? 1.8f : bIceRoute ? 2.22f : Length;
	Lab.Hold = Length + 1.6f;
	if (auto* Cam = CameraPawn())
	{
		Cam->FocusOn((Origin + Aim) * .5);
		if (!Fireball && !Square && Lab.Cinema && Fx.Lv == 3) Cam->FrameSkill(Origin + FVector(0,0,65), Aim + FVector(0,0,55), Length);
	}
}

// Development-only fixture. Use normal targeting and combat resolution without saving a campaign.
void ASFBattleManager::TestCombatWhite()
{
	Battle.rng.seed(42);
	State = ESFState::Animating; // Keep the turn scheduler idle until the first test input.
	Active = 2;
	const int32 Xs[] = {4,5,2,6,6,6}, Zs[] = {9,9,9,9,8,10};
	for (int I=0; I<6; ++I)
	{
		auto& U = Battle.units[I];
		U.x = Xs[I];
		U.z = Zs[I];
		U.hpMax = 150;
		U.hp = I<3 ? 30 : 150;
		UnitActors[I]->SetActorLocation(TileTop(U.x,U.z));
		UnitActors[I]->SetFacing(I<3 ? 1 : -1,0);
		UnitActors[I]->SetShown(true);
	}
	auto& Lys = Battle.units[Active];
	Lys.mp = Lys.mpMax = 120;
	if (auto* Cam = CameraPawn()) Cam->FocusOn(TileTop(4,9));
	const auto Passed = MakeShared<bool>(true);
	auto Shot = [](FString Name) {
		if (FParse::Param(FCommandLine::Get(),TEXT("FXCapture")))
			FScreenshotRequest::RequestScreenshot(Name+TEXT(".png"),false,false);
	};
	const char* Ids[] = {"renewal","sunthread","sunlance","sanctuary","judgment"};
	for (int I=0; I<int(UE_ARRAY_COUNT(Ids)); ++I)
	{
		const std::string Id = Ids[I];
		const int Rank = I==1 || I==4 ? 1 : 3, X = I==2 || I==4 ? 6 : 4;
		Lys.job.learned[Id] = Rank;
		const FString Name = TEXT("White_")+ToF(Id);
		After(.6f+I*2.8f,[=,this] {
			bActed = false;
			if (I<3) *Passed &= Battle.Paint(X,9,sf::Field::Fire,2,3,sf::Team::Enemy);
			if (I==4)
				for (int Enemy=3; Enemy<=5; ++Enemy)
				{
					Battle.units[Enemy].hp=150;
					Battle.units[Enemy].st.protect=3;
				}
			SyncFields(false);
			BeginTarget(Id,Rank);
			HoverTile(X,9);
			*Passed &= WhiteTiles.Num()>0;
			Shot(Name+TEXT("_Aim"));
		});
		After(1.2f+I*2.8f,[=,this] {
			HoverTile(X,9);
			ClickTile(X,9);
			const float LeadIn = CutInAge < CutInDuration ? CutInDuration - CutInAge : 0.f;
			After(LeadIn+.54f,[=] { Shot(Name+TEXT("_Cast")); });
			After(LeadIn+.74f,[=] { Shot(Name+TEXT("_Hit")); });
			After(LeadIn+1.13f,[=,this] {
				const auto& A = Battle.units[0];
				const auto Field = Battle.FieldAt(X,9);
				const bool OK = WhiteTiles.IsEmpty() && (I==0 ? A.hp>30 && A.st.regen && Field==sf::Field::None :
					I==1 ? A.st.barrier==8 && Field==sf::Field::None :
					I==2 ? Battle.units[3].hp<150 && Field==sf::Field::Holy :
					I==3 ? A.st.protect==3 && Field==sf::Field::Holy :
					Battle.units[3].hp<150 && Battle.units[4].hp<150 && Battle.units[5].hp<150 &&
					!Battle.units[3].st.protect && !Battle.units[4].st.protect && !Battle.units[5].st.protect);
				*Passed &= OK;
				Shot(Name+TEXT("_Result"));
				UE_LOG(LogTemp,Display,TEXT("WhiteCombat %s ok=%d field=%d floaters=%d"),*Name,OK,int32(Field),Floaters.Num());
			});
		});
	}
	After(14.4f+CutInDuration,[this,Passed] {
		for (int I=0; I<sf::HOLY_TURNS; ++I) Battle.AgeFields();
		SyncFields(false);
		*Passed &= Battle.FieldAt(4,9)==sf::Field::None && Battle.FieldAt(6,9)==sf::Field::None;
		UE_LOG(LogTemp,Display,TEXT("WhiteCombat passed=%d"),*Passed);
		FPlatformMisc::RequestExitWithStatus(false,*Passed ? 0 : 1);
	});
}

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
	const TArray<bool> OriginalBlocking = {Battle.tiles[Z][X].blocked, Battle.tiles[Z][X+1].blocked, Battle.tiles[Z][X+2].blocked};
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
					bool Pass = Frozen && Battle.tiles[Z][X].water && Battle.tiles[Z][X+2].water;
					for (int32 J=0; J<3; ++J)
						Pass &= Battle.FieldAt(X+J,Z)==sf::Field::None && Battle.tiles[Z][X+J].blocked==OriginalBlocking[J];
					UE_LOG(LogTemp,Display,TEXT("StormCombat water aim=%d frozen=%d passed=%d"),Aim,Frozen,Pass);
					After(.4f,[Pass] { FPlatformMisc::RequestExitWithStatus(false,Pass ? 0 : 1); });
				});
				return;
			}
			bActed = false;
			const int32 ChainRank = FParse::Param(FCommandLine::Get(), TEXT("RankThreeCombat")) ? 3 : 1;
			Mage.job.learned["chain"] = ChainRank;
			Mage.mp = Mage.mpMax;
			BeginTarget("chain",ChainRank);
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
					UE_LOG(LogTemp,Display,TEXT("StormCombat chainRank=%d aim=%d frozen=%d relay=%d charged=%d/%d/%d passed=%d"),
						ChainRank,Aim,Frozen,Relay,Battle.units[3].st.charged,Battle.units[4].st.charged,Battle.units[5].st.charged,Pass);
					After(.3f,[Pass] { FPlatformMisc::RequestExitWithStatus(false,Pass ? 0 : 1); });
				});
			});
		});
	});
}

// -ImpactTest: one foe takes each kind of blow through the real cast path. Checks that the body reacts and comes
// to rest exactly on its tile, then exits 0 on a pass. Add -FXCapture for frames.
void ASFBattleManager::TestImpact()
{
	struct FCase { const char* Id; const TCHAR* Label; int32 AimX; bool bWall; int32 EndX; };
	static const FCase Cases[] = {
		{"cinder", TEXT("Fire"), 3, false, 4},
		{"cinder", TEXT("FireBlocked"), 3, true, 3},
		{"frost", TEXT("Frost"), 3, false, 3},
		{"fulgur", TEXT("Thunder"), 3, false, 3},
		{"voidbolt", TEXT("Shadow"), 3, false, 3},
		{"sunlance", TEXT("Holy"), 3, false, 3},
		{"attack", TEXT("Weapon"), 3, false, 3},
	};
	constexpr int32 Count = UE_ARRAY_COUNT(Cases), Hero = 1, Foe = 3, Blocker = 4, Row = sf::D / 2, Left = 1;
	constexpr float Each = 5.f;
	if (UnitActors.Num() <= Blocker) { UE_LOG(LogTemp, Error, TEXT("Impact: not enough units")); FPlatformMisc::RequestExitWithStatus(false, 1); return; }
	Battle.rng.seed(7);
	Active = Hero;
	State = ESFState::Animating; // otherwise the intro ends and the turn order hands the turn to someone else
	if (ASFCameraPawn* Cam = CameraPawn()) Cam->Zoom(.55f);
	const auto Failures = MakeShared<int32>(0);
	for (int32 N = 0; N < Count; ++N)
	{
		const auto Peak = MakeShared<FVector4f>(0.f, 0.f, 0.f, 0.f); // offset, lift, lean, squash
		After(2.f + N * Each, [this, N]() {
			const FCase& Now = Cases[N];
			Active = Hero;
			State = ESFState::Animating;
			// everyone else waits in a corner; the lane is clean, dry and level
			int32 Spare = 0;
			for (int32 I = 0; I < UnitActors.Num(); ++I)
			{
				sf::Unit& Body = Battle.units[I];
				if (I == Active) { Body.x = Left; Body.z = Row; }
				else if (I == Foe) { Body.x = Left + 3; Body.z = Row; }
				else if (I == Blocker && Now.bWall) { Body.x = Left + 4; Body.z = Row; }
				else { Body.x = Spare++; Body.z = 0; }
				Body.alive = true;
				Body.st = sf::Status{};
				Body.hp = Body.hpMax; // real health: force depends on the share lost
				UnitActors[I]->SetActorLocation(TileTop(Body.x, Body.z));
				UnitActors[I]->SetShown(true);
			}
			for (int32 Z = Row - 3; Z <= Row + 3; ++Z) // no standing flames in front of the target
				for (int32 X = 0; X < sf::W; ++X)
				{
					sf::Tile& Ground = Battle.tiles[Z][X];
					if (Ground.water || Ground.blocked) continue;
					Ground.field = sf::Field::None;
					Ground.fieldTurns = Ground.fieldPower = 0;
				}
			SyncFields(false);
			UnitActors[Active]->SetFacing(1, 0);
			UnitActors[Foe]->SetFacing(-1, 0);
			if (ASFCameraPawn* Cam = CameraPawn()) Cam->FocusOn(TileTop(Left + 3, Row));
			sf::Unit& Caster = Battle.units[Active];
			Caster.mp = Caster.mpMax = 99;
			Caster.job.learned[Now.Id] = 1;
			sf::Resolved Skill = Battle.AbFor(Caster, Now.Id);
			Skill.hitMin = 100;
			if (Skill.id == "attack") Skill.range = 3;
			bActed = false;
			Execute(Active, Skill, Left + Now.AimX, Row);
		});
		for (int32 Frame = 0; Frame < 130; ++Frame)
			After(2.f + N * Each + .02f + Frame / 30.f, [this, N, Frame, Peak]() {
				const sf::BodyReaction& Now = UnitActors[Foe]->GetReaction();
				Peak->X = FMath::Max(Peak->X, FMath::Sqrt(Now.x * Now.x + Now.z * Now.z));
				Peak->Y = FMath::Max(Peak->Y, Now.lift);
				Peak->Z = FMath::Max(Peak->Z, FMath::Abs(Now.lean));
				Peak->W = FMath::Max(Peak->W, FMath::Abs(Now.squash));
				if (FParse::Param(FCommandLine::Get(), TEXT("FXCapture")) && !FScreenshotRequest::IsScreenshotRequested())
					FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("Impact_%d_%s_%03d.png"), N + 1, Cases[N].Label, Frame), false, false);
			});
		After(2.f + (N + 1) * Each - .1f, [this, N, Peak, Failures]() {
			const FCase& Was = Cases[N];
			const sf::Unit& Body = Battle.units[Foe];
			const bool bReacted = Peak->X > 1.f || Peak->W > .01f;
			const bool bPlace = Body.x == Left + Was.EndX && Body.z == Row;
			const bool bRest = UnitActors[Foe]->GetReaction().Resting() && FVector::Dist2D(UnitActors[Foe]->GetActorLocation(), TileTop(Body.x, Body.z)) < 1.f;
			const bool bHurt = Body.hp < Body.hpMax;
			const bool bPass = bHurt && bReacted && bPlace && bRest;
			if (!bPass) ++*Failures;
			UE_LOG(LogTemp, Display, TEXT("Impact %s offset=%.1f lift=%.1f lean=%.1f squash=%.3f at=%d,%d hurt=%d reacted=%d place=%d rest=%d passed=%d"), Was.Label,
				Peak->X, Peak->Y, Peak->Z, Peak->W, Body.x, Body.z, int32(bHurt), int32(bReacted), int32(bPlace), int32(bRest), int32(bPass));
			if (N + 1 < Count) return;
			UE_LOG(LogTemp, Display, TEXT("Impact done failures=%d"), *Failures);
			After(.5f, [Failures]() { FPlatformMisc::RequestExitWithStatus(false, *Failures ? 1 : 0); });
		});
	}
}

// -LandshaperTest: Seren soaks, freezes and blows a foe along the ice through the real controls, then exits 0 on a pass.
void ASFBattleManager::TestLandshaper()
{
	Battle.rng.seed(7);
	Active = 1;
	auto& Seren = Battle.units[Active];
	auto Open = [this](int32 X, int32 Z) {
		const sf::Tile* T = Battle.TileAt(X,Z);
		return T && !T->blocked && !T->water && !T->bridge && !T->tree && !T->crystal && T->field != sf::Field::Holy;
	};
	// the first level run of seven open tiles on this map
	int32 Rx = -1, Rz = -1;
	for (int32 Z = sf::D - 1; Z >= 0 && Rx < 0; --Z)
		for (int32 X = 0; X + 6 < sf::W && Rx < 0; ++X)
		{
			bool bLevel = true;
			for (int32 K = 0; K < 7; ++K) bLevel = bLevel && Open(X+K,Z) && Battle.tiles[Z][X+K].h == Battle.tiles[Z][X].h;
			if (bLevel) { Rx = X; Rz = Z; }
		}
	if (Rx < 0) { UE_LOG(LogTemp,Error,TEXT("Landshaper: no level run")); FPlatformMisc::RequestExitWithStatus(false,1); return; }
	for (int32 I = 0; I < UnitActors.Num(); ++I)
		if (I != Active && Battle.units[I].z == Rz)
			for (int32 Key = 0; Key < sf::W * sf::D; ++Key)
			{
				const int32 X = Key % sf::W, Z = Key / sf::W;
				if (FMath::Abs(Z-Rz) < 2 || !Open(X,Z) || Battle.UnitAt(X,Z)) continue;
				Battle.units[I].x = X; Battle.units[I].z = Z;
				break;
			}
	const int32 Foe = 3;
	Seren.x = Rx; Seren.z = Rz;
	Battle.units[Foe].x = Rx + 1; Battle.units[Foe].z = Rz;
	Battle.units[Foe].hp = Battle.units[Foe].hpMax = 200;
	for (int32 K = 1; K < 7; ++K) Battle.Paint(Rx+K,Rz,sf::Field::None,0,0,sf::Team::Player);
	for (int32 I = 0; I < UnitActors.Num(); ++I)
	{
		UnitActors[I]->SetActorLocation(TileTop(Battle.units[I].x,Battle.units[I].z));
		UnitActors[I]->SetShown(true);
	}
	SyncFields(false);
	if (auto* Cam = CameraPawn()) Cam->FocusOn(TileTop(Rx+3,Rz));
	auto Shot = [](const TCHAR* File) {
		if (FParse::Param(FCommandLine::Get(),TEXT("FXCapture"))) FScreenshotRequest::RequestScreenshot(FString(File),true,false);
	};
	// Act > Landshaping lists exactly the five skills, and Black Magic lists none of them
	auto Count = [this](const TCHAR* Command) {
		OpenAct();
		for (int32 I = 0; I < Menu.Num(); ++I)
			if (Menu[I].Action == Command) { MenuSel = I; MenuConfirm(); break; }
		int32 N = 0;
		for (const auto& E : Menu) N += E.Action.StartsWith(TEXT("ab:")) && sf::Landshaping(std::string(TCHAR_TO_UTF8(*E.Action.Mid(3))));
		return N;
	};
	const bool bMenu = Count(TEXT("skills")) == 0 && Count(TEXT("second")) == 5;
	auto CastAt = [this](const char* Id, int32 X, int32 Z) {
		bActed = false;
		Battle.units[Active].mp = Battle.units[Active].mpMax;
		BeginTarget(Id,1);
		HoverTile(X,Z);
		ClickTile(X,Z);
	};
	After(3.f,[Shot] { Shot(TEXT("Land_1_Menu.png")); });
	After(4.f,[this,Shot,CastAt,Rx,Rz] { CastAt("downpour",Rx+4,Rz); After(.4f,[Shot] { Shot(TEXT("Land_2_Rain.png")); }); });
	After(6.5f,[this,Shot,Rx,Rz] {
		Battle.Paint(Rx+2,Rz,sf::Field::Wet,12,0,sf::Team::Player);
		SyncFields(false);
		bActed = false;
		BeginTarget("flashfreeze",1);
		HoverTile(Rx+3,Rz);
		After(.3f,[Shot] { Shot(TEXT("Land_3_AimFreeze.png")); });
	});
	After(7.5f,[this,Shot,CastAt,Rx,Rz] { CastAt("flashfreeze",Rx+3,Rz); After(2.f,[Shot] { Shot(TEXT("Land_4_Frozen.png")); }); });
	After(10.5f,[this,Shot,Rx,Rz] { bActed = false; BeginTarget("gale",1); HoverTile(Rx+1,Rz); After(.3f,[Shot] { Shot(TEXT("Land_5_AimGale.png")); }); });
	After(11.5f,[CastAt,Rx,Rz] { CastAt("gale",Rx+1,Rz); });
	After(14.5f,[this,Shot,bMenu,Rx,Rz,Foe] {
		Shot(TEXT("Land_6_Slid.png"));
		const auto& Pushed = Battle.units[Foe];
		const bool bIce = Battle.FieldAt(Rx+2,Rz) == sf::Field::Ice && Battle.FieldAt(Rx+5,Rz) == sf::Field::Ice;
		const bool bSlid = Pushed.x == Rx+6 && Pushed.z == Rz &&
			FVector::Dist2D(UnitActors[Foe]->GetActorLocation(),TileTop(Rx+6,Rz)) < 5.f;
		const bool bPass = bMenu && bIce && bSlid;
		UE_LOG(LogTemp,Display,TEXT("Landshaper menu=%d frozen=%d slid=%d at=%d,%d passed=%d"),int32(bMenu),int32(bIce),int32(bSlid),Pushed.x,Pushed.z,int32(bPass));
		After(1.f,[bPass] { FPlatformMisc::RequestExitWithStatus(false,bPass ? 0 : 1); });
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
	const int32 FireRank = FParse::Param(FCommandLine::Get(), TEXT("RankThreeCombat")) ? 3 : 1;
	Battle.units[Active].job.learned["fireball"] = FireRank;
	BeginTarget("fireball",FireRank);
	HoverTile(5,9);
	const bool Aim = FireArea.Num() == 9 && FireNotches.Num() == 9 && Preview.Others == 2;
	auto Shot = [](const TCHAR* File) {
		if (FParse::Param(FCommandLine::Get(),TEXT("FXCapture")))
			FScreenshotRequest::RequestScreenshot(FString(File),false,false);
	};
	After(.85f,[this,Shot] { HoverTile(5,9); Shot(TEXT("Combat_Aim.png")); });
	After(1.2f,[this,Before,Aim,Shot,FireRank] {
		HoverTile(5,9);
		ClickTile(5,9);
		UE_LOG(LogTemp,Display,TEXT("FireballCombat rank=%d spent=%d"),FireRank,Before-Battle.units[Active].mp);
		const bool CastOK = Aim && bFireCasting && Battle.units[Active].mp == Before - sf::Abilities().at("fireball").levels[FireRank-1].mp;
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
