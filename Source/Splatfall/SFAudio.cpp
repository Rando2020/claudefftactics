#include "SFAudio.h"

#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Sound/SoundWaveProcedural.h"

// ------------------------------------------------------------------ tiny synthesiser
namespace
{
constexpr int32 SFCueSampleRate = 32000;
constexpr float TwoPi = 6.28318530718f;

float MidiHz(float M) { return 440.f * FMath::Pow(2.f, (M - 69.f) / 12.f); }

enum class EW : uint8 { Sine, Tri, Square, Saw };

float Osc(EW W, float Ph)
{
	const float P = Ph - FMath::FloorToFloat(Ph);
	switch (W)
	{
	case EW::Sine: return FMath::Sin(TwoPi * P);
	case EW::Tri: return 4.f * FMath::Abs(P - .5f) - 1.f;
	case EW::Square: return P < .5f ? .7f : -.7f;
	default: return 2.f * P - 1.f;
	}
}

struct FBuf
{
	TArray<float> S;
	int32 Wrap = 0; // > 0: a seamless loop, anything written past the end lands at the start

	void Ensure(float EndSec)
	{
		if (Wrap > 0) return;
		const int32 N = FMath::CeilToInt(EndSec * SFCueSampleRate) + 1;
		if (S.Num() < N) S.SetNumZeroed(N);
	}
	void Add(int32 I, float V)
	{
		if (Wrap > 0) S[I % Wrap] += V;
		else if (S.IsValidIndex(I)) S[I] += V;
	}
};

// Pitch sweeps exponentially from F0 to F1. Envelope: linear attack, then (1-t)^Pow decay to the end.
void Tone(FBuf& B, float T0, float Dur, float F0, float F1, EW W, float Amp, float Attack = .004f, float Pow = 1.5f, float Vib = 0.f, float VibHz = 5.5f)
{
	B.Ensure(T0 + Dur);
	const int32 I0 = FMath::RoundToInt(T0 * SFCueSampleRate), N = FMath::Max(1, FMath::RoundToInt(Dur * SFCueSampleRate));
	float Ph = 0.f;
	for (int32 i = 0; i < N; ++i)
	{
		const float T = static_cast<float>(i) / SFCueSampleRate, K = static_cast<float>(i) / N;
		float F = F0 * FMath::Pow(F1 / F0, K);
		if (Vib > 0.f) F *= 1.f + Vib * FMath::Sin(TwoPi * VibHz * T);
		Ph += F / SFCueSampleRate;
		const float Env = FMath::Min(1.f, T / FMath::Max(Attack, 1e-4f)) * FMath::Pow(1.f - K, Pow);
		B.Add(I0 + i, Amp * Env * Osc(W, Ph));
	}
}

// Sustained note with attack and release, two slightly detuned voices for width.
void Pad(FBuf& B, float T0, float Dur, float F, EW W, float Amp, float Attack, float Release, float DetuneCents = 7.f)
{
	B.Ensure(T0 + Dur);
	const int32 I0 = FMath::RoundToInt(T0 * SFCueSampleRate), N = FMath::Max(1, FMath::RoundToInt(Dur * SFCueSampleRate));
	const float Fa = F * FMath::Pow(2.f, DetuneCents / 1200.f), Fb = F / FMath::Pow(2.f, DetuneCents / 1200.f);
	float Pa = 0.f, Pb = .37f, Lp = 0.f;
	const float A = 1.f - FMath::Exp(-TwoPi * 2200.f / SFCueSampleRate); // soften the edges
	for (int32 i = 0; i < N; ++i)
	{
		const float T = static_cast<float>(i) / SFCueSampleRate;
		Pa += Fa / SFCueSampleRate;
		Pb += Fb / SFCueSampleRate;
		const float Env = FMath::Min(1.f, T / Attack) * FMath::Clamp((Dur - T) / Release, 0.f, 1.f);
		const float X = .5f * (Osc(W, Pa) + Osc(W, Pb));
		Lp += A * (X - Lp);
		B.Add(I0 + i, Amp * Env * Lp);
	}
}

// Filtered noise. Low-pass cutoff sweeps Lp0 -> Lp1; Hp > 0 also removes everything under Hp.
void Noise(FBuf& B, float T0, float Dur, float Amp, float Attack, float Pow, float Lp0, float Lp1, float Hp, uint32 Seed)
{
	B.Ensure(T0 + Dur);
	FRandomStream R(static_cast<int32>(Seed));
	const int32 I0 = FMath::RoundToInt(T0 * SFCueSampleRate), N = FMath::Max(1, FMath::RoundToInt(Dur * SFCueSampleRate));
	float Lp = 0.f, Low = 0.f;
	const float Ah = Hp > 0.f ? 1.f - FMath::Exp(-TwoPi * Hp / SFCueSampleRate) : 0.f;
	for (int32 i = 0; i < N; ++i)
	{
		const float T = static_cast<float>(i) / SFCueSampleRate, K = static_cast<float>(i) / N;
		const float Fc = Lp0 * FMath::Pow(Lp1 / Lp0, K);
		const float A = 1.f - FMath::Exp(-TwoPi * Fc / SFCueSampleRate);
		Lp += A * (R.FRandRange(-1.f, 1.f) - Lp);
		float Y = Lp;
		if (Hp > 0.f) { Low += Ah * (Y - Low); Y -= Low; }
		const float Env = FMath::Min(1.f, T / FMath::Max(Attack, 1e-4f)) * FMath::Pow(1.f - K, Pow);
		B.Add(I0 + i, Amp * Env * Y);
	}
}

// Random sharp ticks: electricity, rocks, embers.
void Crackle(FBuf& B, float T0, float Dur, float Rate, float Amp, uint32 Seed)
{
	FRandomStream R(static_cast<int32>(Seed));
	const int32 Count = FMath::Max(1, FMath::RoundToInt(Dur * Rate));
	for (int32 c = 0; c < Count; ++c)
	{
		const float T = T0 + R.FRand() * Dur;
		const float Fade = 1.f - (T - T0) / Dur;
		Noise(B, T, .004f + R.FRand() * .01f, Amp * Fade * R.FRandRange(.4f, 1.f), .0005f, 2.f, 9000.f, 3000.f, 800.f, R.RandHelper(1 << 30));
	}
}

// A bell: a sine with an inharmonic partial.
void Bell(FBuf& B, float T0, float Dur, float F, float Amp)
{
	Tone(B, T0, Dur, F, F, EW::Sine, Amp, .002f, 2.2f);
	Tone(B, T0, Dur * .6f, F * 2.76f, F * 2.76f, EW::Sine, Amp * .35f, .002f, 3.f);
}

void Sparkle(FBuf& B, float T0, float Dur, float LoMidi, float HiMidi, int32 Count, float Amp, uint32 Seed)
{
	FRandomStream R(static_cast<int32>(Seed));
	for (int32 c = 0; c < Count; ++c) Bell(B, T0 + R.FRand() * Dur, .25f, MidiHz(R.FRandRange(LoMidi, HiMidi)), Amp * R.FRandRange(.5f, 1.f));
}

TArray<uint8> ToPcm(const FBuf& B, float Peak = .8f)
{
	float Max = 1e-4f;
	for (float V : B.S) Max = FMath::Max(Max, FMath::Abs(V));
	const float G = Peak / Max;
	TArray<uint8> Out;
	Out.SetNumUninitialized(B.S.Num() * 2);
	int16* D = reinterpret_cast<int16*>(Out.GetData());
	for (int32 i = 0; i < B.S.Num(); ++i) D[i] = static_cast<int16>(FMath::Clamp(FMath::Tanh(B.S[i] * G * 1.1f) * 32000.f, -32767.f, 32767.f));
	return Out;
}

// ------------------------------------------------------------------ the battle theme
// An original loop in D minor, 96 BPM, 8 bars played twice (the repeat lifts the arpeggio an octave
// and adds a lead). Seamless: tails past the end wrap to the start.
TArray<uint8> RenderMusic()
{
	const float Beat = 60.f / 96.f, Bar = Beat * 4.f;
	const int32 Bars = 16;
	FBuf B;
	B.Wrap = FMath::RoundToInt(Bar * Bars * SFCueSampleRate);
	B.S.SetNumZeroed(B.Wrap);

	struct FChord { int32 T[3]; int32 Bass; };
	const FChord Prog[8] = {
		{{62, 65, 69}, 38}, // Dm
		{{62, 65, 70}, 34}, // Bb
		{{60, 65, 69}, 41}, // F
		{{60, 64, 67}, 36}, // C
		{{62, 65, 69}, 38}, // Dm
		{{62, 65, 70}, 34}, // Bb
		{{62, 67, 70}, 43}, // Gm
		{{61, 64, 69}, 45}, // A
	};
	const int32 Arp[8] = {0, 1, 2, 3, 2, 1, 0, 1};

	for (int32 b = 0; b < Bars; ++b)
	{
		const FChord& C = Prog[b % 8];
		const bool bLift = b >= 8;
		const float T = b * Bar;

		for (int32 n = 0; n < 3; ++n) Pad(B, T, Bar + .25f, MidiHz(C.T[n]), EW::Saw, .045f, .35f, .4f);

		// bass: root on 1 and 3, a pickup on the "and" of 4
		Tone(B, T, Beat * 1.6f, MidiHz(C.Bass), MidiHz(C.Bass), EW::Tri, .32f, .006f, .8f);
		Tone(B, T + Beat * 2.f, Beat * 1.4f, MidiHz(C.Bass), MidiHz(C.Bass), EW::Tri, .28f, .006f, .8f);
		Tone(B, T + Beat * 3.5f, Beat * .45f, MidiHz(C.Bass + 7), MidiHz(C.Bass + 7), EW::Tri, .2f, .006f, 1.f);

		// arpeggio in eighths
		for (int32 e = 0; e < 8; ++e)
		{
			const int32 Idx = Arp[e];
			const int32 Note = (Idx == 3 ? C.T[0] + 12 : C.T[Idx]) + (bLift ? 12 : 0);
			Tone(B, T + e * Beat * .5f, Beat * .45f, MidiHz(Note), MidiHz(Note), EW::Tri, bLift ? .07f : .085f, .003f, 2.2f);
		}

		// lead on the repeat: the chord's top note, then a step toward the next chord
		if (bLift)
		{
			const int32 Next = Prog[(b + 1) % 8].T[2] + 12;
			Tone(B, T, Beat * 1.9f, MidiHz(C.T[2] + 12), MidiHz(C.T[2] + 12), EW::Sine, .11f, .05f, .6f, .006f);
			Tone(B, T + Beat * 2.f, Beat * 1.9f, MidiHz(Next), MidiHz(Next), EW::Sine, .1f, .05f, .6f, .006f);
		}

		// drums: a soft march
		for (int32 k = 0; k < 4; ++k)
		{
			const float Bt = T + k * Beat;
			if (k == 0 || k == 2) Tone(B, Bt, .22f, 110.f, 45.f, EW::Sine, .42f, .001f, 2.f);
			else Noise(B, Bt, .14f, bLift ? .12f : .08f, .001f, 2.2f, 3200.f, 1400.f, 300.f, 1000 + b * 4 + k);
			Noise(B, Bt + Beat * .5f, .035f, .045f, .001f, 2.f, 9000.f, 7000.f, 5000.f, 5000 + b * 4 + k);
		}
	}
	return ToPcm(B, .7f);
}

// ------------------------------------------------------------------ effects
TMap<FName, TArray<uint8>> RenderEffects()
{
	TMap<FName, TArray<uint8>> Out;
	auto Make = [&Out](const TCHAR* Name, TFunctionRef<void(FBuf&)> Fn, float Peak = .8f) {
		FBuf B;
		Fn(B);
		Out.Add(FName(Name), ToPcm(B, Peak));
	};

	// casts
	Make(TEXT("whoosh"), [](FBuf& B) {
		Noise(B, 0.f, .28f, .5f, .12f, 1.5f, 600.f, 3500.f, 200.f, 11);
	}, .5f);
	Make(TEXT("charge"), [](FBuf& B) {
		Tone(B, 0.f, .8f, 220.f, 880.f, EW::Sine, .2f, .3f, .4f, .02f, 9.f);
		Tone(B, 0.f, .8f, 330.f, 1320.f, EW::Tri, .06f, .3f, .4f, .02f, 7.f);
		Noise(B, 0.f, .8f, .07f, .5f, .5f, 2000.f, 7000.f, 1500.f, 13);
	}, .5f);
	Make(TEXT("charge_holy"), [](FBuf& B) {
		const float N[4] = {72.f, 76.f, 79.f, 84.f};
		for (int32 i = 0; i < 4; ++i) Tone(B, i * .12f, .7f - i * .08f, MidiHz(N[i]), MidiHz(N[i]), EW::Sine, .14f, .08f, 1.f, .004f);
		Sparkle(B, .1f, .6f, 88.f, 100.f, 10, .05f, 17);
	}, .5f);

	// hits
	Make(TEXT("hit"), [](FBuf& B) {
		Tone(B, 0.f, .16f, 160.f, 55.f, EW::Sine, .7f, .001f, 2.5f);
		Noise(B, 0.f, .09f, .45f, .001f, 2.f, 5000.f, 1500.f, 0.f, 19);
	});
	Make(TEXT("hit_heavy"), [](FBuf& B) {
		Tone(B, 0.f, .36f, 120.f, 40.f, EW::Sine, .85f, .001f, 2.f);
		Tone(B, 0.f, .2f, 60.f, 35.f, EW::Square, .15f, .001f, 2.f);
		Noise(B, 0.f, .25f, .5f, .001f, 1.5f, 4000.f, 600.f, 0.f, 23);
	});
	Make(TEXT("miss"), [](FBuf& B) {
		Noise(B, 0.f, .22f, .3f, .02f, 1.2f, 3000.f, 900.f, 300.f, 29);
		Tone(B, 0.f, .18f, 900.f, 500.f, EW::Sine, .06f, .01f, 1.5f);
	}, .45f);
	Make(TEXT("heal"), [](FBuf& B) {
		const float N[4] = {72.f, 76.f, 79.f, 84.f};
		for (int32 i = 0; i < 4; ++i) Tone(B, i * .06f, .55f, MidiHz(N[i]), MidiHz(N[i]), EW::Tri, .13f, .01f, 1.4f, .004f);
		Sparkle(B, .05f, .4f, 90.f, 100.f, 8, .05f, 31);
	}, .5f);
	Make(TEXT("buff"), [](FBuf& B) {
		Bell(B, 0.f, .9f, MidiHz(79.f), .2f);
		Bell(B, .08f, .9f, MidiHz(86.f), .15f);
	}, .5f);

	// impacts by element
	Make(TEXT("boom"), [](FBuf& B) {
		Noise(B, 0.f, .9f, .7f, .002f, 1.8f, 2500.f, 200.f, 0.f, 37);
		Tone(B, 0.f, .5f, 90.f, 30.f, EW::Sine, .75f, .001f, 1.8f);
		Crackle(B, .05f, .6f, 60.f, .2f, 41);
	});
	Make(TEXT("ice"), [](FBuf& B) {
		FRandomStream R(43);
		const float F[4] = {2093.f, 2637.f, 3136.f, 3951.f};
		for (int32 i = 0; i < 4; ++i) Bell(B, i * .02f, .6f, F[i] * R.FRandRange(.98f, 1.02f), .1f);
		Noise(B, 0.f, .08f, .4f, .001f, 2.f, 9000.f, 6000.f, 2000.f, 47);
		Tone(B, 0.f, .4f, 1800.f, 2600.f, EW::Sine, .05f, .01f, 1.f);
	}, .6f);
	Make(TEXT("zap"), [](FBuf& B) {
		Crackle(B, 0.f, .45f, 400.f, .4f, 53);
		Tone(B, 0.f, .45f, 120.f, 110.f, EW::Saw, .12f, .002f, 1.f);
		Noise(B, 0.f, .3f, .15f, .001f, 1.5f, 8000.f, 3000.f, 1000.f, 59);
	});
	Make(TEXT("holy"), [](FBuf& B) {
		const float N[4] = {72.f, 76.f, 79.f, 84.f};
		for (float M : N) Pad(B, 0.f, 1.1f, MidiHz(M), EW::Tri, .1f, .04f, .8f);
		Tone(B, 0.f, 1.f, MidiHz(96.f), MidiHz(96.f), EW::Sine, .05f, .02f, 1.f);
		Noise(B, 0.f, .9f, .06f, .05f, 1.f, 6000.f, 9000.f, 3000.f, 61);
	}, .6f);
	Make(TEXT("void"), [](FBuf& B) {
		Tone(B, 0.f, .8f, 220.f, 55.f, EW::Saw, .14f, .02f, 1.2f);
		Tone(B, 0.f, .8f, 231.f, 52.f, EW::Saw, .12f, .02f, 1.2f);
		Noise(B, 0.f, .7f, .2f, .02f, 1.2f, 400.f, 150.f, 0.f, 67);
	});
	Make(TEXT("quake"), [](FBuf& B) {
		Tone(B, 0.f, .7f, 70.f, 30.f, EW::Sine, .85f, .002f, 1.5f);
		Noise(B, 0.f, .7f, .55f, .005f, 1.4f, 900.f, 120.f, 0.f, 71);
		Crackle(B, .05f, .5f, 40.f, .25f, 73);
	});

	// results
	Make(TEXT("death"), [](FBuf& B) {
		Tone(B, 0.f, .9f, MidiHz(84.f), MidiHz(60.f), EW::Tri, .14f, .01f, 1.2f);
		Sparkle(B, 0.f, .7f, 84.f, 96.f, 10, .04f, 79);
	}, .5f);
	Make(TEXT("victory"), [](FBuf& B) {
		struct FN { float T, M, D; };
		const FN Mel[7] = {{0.f, 67.f, .14f}, {.15f, 67.f, .14f}, {.3f, 67.f, .14f}, {.45f, 72.f, .5f}, {1.f, 70.f, .4f}, {1.45f, 74.f, .4f}, {1.9f, 72.f, 1.3f}};
		for (const FN& N : Mel)
		{
			Tone(B, N.T, N.D, MidiHz(N.M), MidiHz(N.M), EW::Square, .12f, .004f, .7f);
			Tone(B, N.T, N.D, MidiHz(N.M - 12.f), MidiHz(N.M - 12.f), EW::Tri, .1f, .004f, .7f);
		}
		for (float M : {60.f, 64.f, 67.f}) Pad(B, 1.9f, 1.4f, MidiHz(M), EW::Saw, .06f, .05f, .8f);
		Tone(B, 1.9f, .4f, 110.f, 45.f, EW::Sine, .4f, .001f, 2.f);
	}, .6f);
	Make(TEXT("defeat"), [](FBuf& B) {
		struct FN { float T, M, D; };
		const FN Mel[4] = {{0.f, 64.f, .55f}, {.5f, 63.f, .55f}, {1.f, 62.f, .55f}, {1.5f, 57.f, 1.6f}};
		for (const FN& N : Mel) Tone(B, N.T, N.D, MidiHz(N.M), MidiHz(N.M), EW::Tri, .16f, .02f, .8f, .005f);
		for (float M : {45.f, 48.f, 52.f}) Pad(B, 1.5f, 1.8f, MidiHz(M), EW::Saw, .05f, .2f, 1.f);
	}, .55f);

	// Cut the UI from the same impacts, air and glass as the battlefield.
	// All edits run once at startup. Each slice fades out before its cut.
	auto Slice = [&Out](FBuf& Dest, const TCHAR* SourceId, float Delay, float Length, float Rate, float Gain)
	{
		const TArray<uint8>& Bytes = Out.FindChecked(FName(SourceId));
		const int16* Samples = reinterpret_cast<const int16*>(Bytes.GetData());
		const int32 Offset = FMath::RoundToInt(SFCueSampleRate * Delay);
		const int32 Count = FMath::Min(FMath::RoundToInt(SFCueSampleRate * Length), FMath::FloorToInt((Bytes.Num() / 2 - 1) / Rate));
		Dest.Ensure(Delay + Length);
		for (int32 i = 0; i < Count; ++i)
		{
			const float Pos = i * Rate;
			const int32 J = FMath::FloorToInt(Pos);
			const float V = FMath::Lerp(float(Samples[J]), float(Samples[J + 1]), Pos - J);
			const float Fade = FMath::Min(1.f, (Count - i - 1) / (.35f * Count));
			Dest.Add(Offset + i, V * Fade * Gain / 32768.f);
		}
	};

	Make(TEXT("menu_move"), [&](FBuf& B) {
		Slice(B, TEXT("hit"), 0.f, .046f, 1.85f, 1.f);
		Slice(B, TEXT("ice"), 0.f, .032f, .55f, .28f);
	}, .23f);
	Make(TEXT("menu_open"), [&](FBuf& B) {
		Slice(B, TEXT("menu_move"), 0.f, .05f, 1.f, 1.f);
		Slice(B, TEXT("whoosh"), 0.f, .19f, 1.36f, .38f);
	}, .29f);
	Make(TEXT("menu_confirm"), [&](FBuf& B) {
		Slice(B, TEXT("hit"), 0.f, .09f, 1.28f, .9f);
		Slice(B, TEXT("buff"), .009f, .26f, 1.f, .62f);
	}, .41f);
	Make(TEXT("menu_cancel"), [&](FBuf& B) {
		Slice(B, TEXT("whoosh"), 0.f, .14f, 1.6f, .65f);
		Slice(B, TEXT("hit"), .042f, .12f, .92f, 1.f);
	}, .32f);
	Make(TEXT("menu_denied"), [&](FBuf& B) {
		Slice(B, TEXT("hit"), 0.f, .075f, .84f, 1.f);
		Slice(B, TEXT("hit"), .082f, .09f, .72f, .68f);
	}, .31f);
	Make(TEXT("turn_ally"), [&](FBuf& B) {
		Slice(B, TEXT("menu_open"), 0.f, .23f, .78f, 1.f);
		Slice(B, TEXT("buff"), .04f, .42f, .75f, .46f);
	}, .34f);
	Make(TEXT("turn_enemy"), [&](FBuf& B) {
		Slice(B, TEXT("whoosh"), 0.f, .37f, .72f, .65f);
		Slice(B, TEXT("hit"), .09f, .25f, .59f, 1.f);
	}, .36f);
	Make(TEXT("levelup"), [&](FBuf& B) {
		Slice(B, TEXT("menu_confirm"), 0.f, .3f, .85f, 1.f);
		Slice(B, TEXT("whoosh"), 0.f, .38f, .72f, .48f);
		Slice(B, TEXT("holy"), .09f, 1.35f, .8f, .51f);
		Slice(B, TEXT("ice"), .18f, 1.18f, .52f, .48f);
		Slice(B, TEXT("buff"), .21f, 1.56f, .62f, .66f);
	}, .59f);

	return Out;
}
} // namespace

// ------------------------------------------------------------------ component
USFAudioComponent::USFAudioComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bTickEvenWhenPaused = true;
}

void USFAudioComponent::BeginPlay()
{
	Super::BeginPlay();
	RenderAll();

	MusicWave = MakeWave();
	FeedMusic();
	MusicComp = UGameplayStatics::CreateSound2D(this, MusicWave, MusicVolume, 1.f, 0.f, nullptr, false, false);
	if (MusicComp)
	{
		MusicComp->bIsUISound = true; // keep playing through pause and hit-stop
		MusicComp->Play();
	}
}

void USFAudioComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (MusicComp) MusicComp->Stop();
	for (FLive& L : Live)
		if (UAudioComponent* C = L.Comp.Get()) C->Stop();
	Live.Reset();
	Super::EndPlay(Reason);
}

void USFAudioComponent::RenderAll()
{
	const double T0 = FPlatformTime::Seconds();
	Pcm = RenderEffects();
	MusicLoop = RenderMusic();
	UE_LOG(LogTemp, Log, TEXT("Splatfall audio: %d effects and a %.1f s theme synthesised in %.0f ms"), Pcm.Num(), MusicLoop.Num() / 2.f / SFCueSampleRate, (FPlatformTime::Seconds() - T0) * 1000.0);
}

USoundWaveProcedural* USFAudioComponent::MakeWave() const
{
	USoundWaveProcedural* W = NewObject<USoundWaveProcedural>(const_cast<USFAudioComponent*>(this));
	W->SetSampleRate(SFCueSampleRate);
	W->NumChannels = 1;
	W->Duration = INDEFINITELY_LOOPING_DURATION;
	W->SoundGroup = SOUNDGROUP_Default;
	W->bLooping = false;
	return W;
}

void USFAudioComponent::FeedMusic()
{
	// keep about one loop queued ahead; the procedural wave plays the queue back to back
	if (MusicWave && MusicLoop.Num() > 0 && MusicWave->GetAvailableAudioByteCount() < MusicLoop.Num())
		MusicWave->QueueAudio(MusicLoop.GetData(), MusicLoop.Num());
}

void USFAudioComponent::Play(FName Id, float Volume, float PitchJitter)
{
	const TArray<uint8>* Data = Pcm.Find(Id);
	if (!Data || Data->Num() == 0 || !GetWorld()) return;

	const double Now = FPlatformTime::Seconds();
	const double Interval = Id == TEXT("menu_move") ? .065 : (Id == TEXT("menu_denied") ? .18 : .03);
	if (const double* Last = LastPlayed.Find(Id); Last && Now - *Last < Interval) return;
	if (Id == TEXT("levelup") && Now >= DuckUntil) DuckMusic(.48f, 1.25f);
	LastPlayed.Add(Id, Now);

	USoundWaveProcedural* W = MakeWave();
	W->QueueAudio(Data->GetData(), Data->Num());
	const float Pitch = 1.f + FMath::FRandRange(-PitchJitter, PitchJitter);
	UAudioComponent* C = UGameplayStatics::CreateSound2D(this, W, Volume * SfxVolume, Pitch, 0.f, nullptr, false, true);
	if (!C) return;
	C->bIsUISound = true;
	C->Play();
	// a procedural wave never ends by itself, so stop it once its samples have played
	Live.Add({C, Now + Data->Num() / 2.0 / SFCueSampleRate / Pitch + .15});
}

void USFAudioComponent::ToggleMusic() { bMusic = !bMusic; }

void USFAudioComponent::DuckMusic(float To, float Seconds)
{
	DuckTarget = To;
	DuckUntil = FPlatformTime::Seconds() + Seconds;
}

void USFAudioComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	const double Now = FPlatformTime::Seconds();

	for (int32 i = Live.Num() - 1; i >= 0; --i)
	{
		UAudioComponent* C = Live[i].Comp.Get();
		if (!C) { Live.RemoveAtSwap(i); continue; }
		if (Now >= Live[i].EndTime) { C->Stop(); Live.RemoveAtSwap(i); }
	}

	FeedMusic();
	if (DuckUntil > 0.0 && Now >= DuckUntil) { DuckTarget = 1.f; DuckUntil = 0.0; }
	// real-time smoothing, so hit-stop and slow-mo don't stall the fade
	const float RealDt = FMath::Min(static_cast<float>(FApp::GetDeltaTime()), .1f);
	Duck = FMath::FInterpTo(Duck, DuckTarget, RealDt, 4.f);
	if (MusicComp) MusicComp->SetVolumeMultiplier(FMath::Max(.0001f, MusicVolume * Duck * (bMusic ? 1.f : 0.f)));
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSFCueTest, "Splatfall.Audio.Interface",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSFCueTest::RunTest(const FString&)
{
	const TMap<FName, TArray<uint8>> Clips = RenderEffects();
	for (const TCHAR* Key : {TEXT("menu_move"), TEXT("menu_open"), TEXT("menu_confirm"), TEXT("menu_cancel"),
		TEXT("menu_denied"), TEXT("turn_ally"), TEXT("turn_enemy"), TEXT("levelup")})
	{
		const TArray<uint8>* Bytes = Clips.Find(FName(Key));
		if (!Bytes || Bytes->Num() < 2 || Bytes->Num() % 2 != 0)
		{
			AddError(FString::Printf(TEXT("Missing or malformed cue %s"), Key));
			continue;
		}
		const int16* Samples = reinterpret_cast<const int16*>(Bytes->GetData());
		const int32 Count = Bytes->Num() / 2;
		int32 Peak = 0;
		for (int32 i = 0; i < Count; ++i) Peak = FMath::Max(Peak, FMath::Abs(int32(Samples[i])));
		TestTrue(FString::Printf(TEXT("%s audible with headroom"), Key), Peak > 1000 && Peak < 30000);
		TestTrue(FString::Printf(TEXT("%s ends cleanly"), Key), Samples[Count - 1] == 0);
		AddInfo(FString::Printf(TEXT("%s: %d ms, peak %d"), Key, Count * 1000 / SFCueSampleRate, Peak));
	}
	return !HasAnyErrors();
}
#endif
