#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SFAudio.generated.h"

class UAudioComponent;
class USoundWaveProcedural;

// The built-in sound bank supports optional recorded WAV overrides.
// Recordings are optional in both the editor and packaged builds.
UCLASS(ClassGroup = (Splatfall))
class SPLATFALL_API USFAudioComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USFAudioComponent();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	// Plays a synthesised effect by name (see SFAudio.cpp for the list). PitchJitter varies each play a little.
	void Play(FName Id, float Volume = 1.f, float PitchJitter = .04f, float FitSeconds = 0.f, float Rate = 1.f);
	void SpellImpact(const FString& AbilityId, const FString& Job, int32 Rank);
	void ToggleMusic();
	void EnterCombatMusic();
	void UpdateScore(int32 Fire, int32 Ice, int32 Holy, bool bFallen, bool bLastEnemy);
	void FinishCombatMusic();
#if !UE_BUILD_SHIPPING
	int32 MusicPage = -1;
	void BrowseMusic(int32 Step, bool bClose = false);
	void AdjustMusic(float Change);
	bool HasTrack(int32 Page) const;
#endif
	void CastCue(const FString& AbilityId, const FString& Job, int32 Rank, bool bPhysical, bool bHoly, float ChargeSeconds);
#if !UE_BUILD_SHIPPING
	bool bSoundLab = false;
	int32 CueIndex = 0;
	TArray<FName> CueList;
	void ToggleLab();
	void Preview(int32 Step, float GainDelta, bool bReset);
	float CueGain(FName Id) const { return Gains.FindRef(Id, 1.f); }
	bool IsRecording(FName Id) const { return Recordings.Contains(Id); }
	float CueSeconds(FName Id) const;
#endif
	void DuckMusic(float To, float Seconds); // e.g. under the victory fanfare

	UPROPERTY(EditAnywhere, Category = "Splatfall|Audio", meta = (ClampMin = "0", ClampMax = "2"))
	float MusicVolume = .55f;

	UPROPERTY(EditAnywhere, Category = "Splatfall|Audio", meta = (ClampMin = "0", ClampMax = "2"))
	float SfxVolume = .9f;

	UPROPERTY(EditAnywhere, Category = "Splatfall|Audio")
	bool bMusic = true;

private:
	TMap<FName, float> Gains;
	TSet<FName> Recordings;
	TWeakObjectPtr<UAudioComponent> Audition;
	void RenderAll();
	USoundWaveProcedural* MakeWave() const;
	void FeedMusic();

	TMap<FName, TArray<uint8>> Pcm;     // 16-bit mono
	TMap<FName, double> LastPlayed;     // real time, to stop identical sounds stacking
	TSharedPtr<struct FSFScoreMixer> Score;

	struct FLive { TWeakObjectPtr<UAudioComponent> Comp; double EndTime = 0.0; };
	TArray<FLive> Live;

	UPROPERTY()
	TObjectPtr<UAudioComponent> MusicComp;
	UPROPERTY()
	TObjectPtr<USoundWaveProcedural> MusicWave;

	float Duck = 1.f, DuckTarget = 1.f;
	double DuckUntil = 0.0;
};
