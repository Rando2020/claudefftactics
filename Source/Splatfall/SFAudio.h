#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SFAudio.generated.h"

class UAudioComponent;
class USoundWaveProcedural;

// All of Splatfall's sound, synthesised in code at BeginPlay so the game needs no audio assets:
// a looping battle theme and one-shot effects for the menu, casts, impacts, turns and results.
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
	void Play(FName Id, float Volume = 1.f, float PitchJitter = .04f);
	void ToggleMusic();
	void DuckMusic(float To, float Seconds); // e.g. under the victory fanfare

	UPROPERTY(EditAnywhere, Category = "Splatfall|Audio", meta = (ClampMin = "0", ClampMax = "2"))
	float MusicVolume = .55f;

	UPROPERTY(EditAnywhere, Category = "Splatfall|Audio", meta = (ClampMin = "0", ClampMax = "2"))
	float SfxVolume = .9f;

	UPROPERTY(EditAnywhere, Category = "Splatfall|Audio")
	bool bMusic = true;

private:
	void RenderAll();
	USoundWaveProcedural* MakeWave() const;
	void FeedMusic();

	TMap<FName, TArray<uint8>> Pcm;     // 16-bit mono
	TMap<FName, double> LastPlayed;     // real time, to stop identical sounds stacking
	TArray<uint8> MusicLoop;

	struct FLive { TWeakObjectPtr<UAudioComponent> Comp; double EndTime = 0.0; };
	TArray<FLive> Live;

	UPROPERTY()
	TObjectPtr<UAudioComponent> MusicComp;
	UPROPERTY()
	TObjectPtr<USoundWaveProcedural> MusicWave;

	float Duck = 1.f, DuckTarget = 1.f;
	double DuckUntil = 0.0;
};
