#include "SFAudio.h"
#include "SFSpellStyle.h"

#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Audio.h"
#include "HAL/FileManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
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

	// Recut existing cues. The three ranks keep the same attack for each family.
	for (const TCHAR* Family : {TEXT("charge"), TEXT("charge_holy"), TEXT("whoosh")})
	{
		const FString Prefix(Family);
		Make(*(Prefix + TEXT("_2")), [&](FBuf& B) {
			Slice(B, Family, 0.f, .78f, 1.f, 1.f);
			Slice(B, TEXT("ice"), .055f, .23f, .66f, .33f);
		}, .52f);
		Make(*(Prefix + TEXT("_3")), [&](FBuf& B) {
			Slice(B, Family, 0.f, .8f, 1.f, 1.f);
			Slice(B, TEXT("hit"), 0.f, .15f, .76f, .52f);
			Slice(B, TEXT("ice"), .045f, .52f, .55f, .45f);
			Slice(B, TEXT("buff"), .16f, .72f, .83f, .44f);
		}, .58f);
	}
	Make(TEXT("armor"), [&](FBuf& B) {
		Slice(B, TEXT("hit"), 0.f, .14f, 1.f, 1.f);
		Slice(B, TEXT("ice"), .004f, .19f, .43f, .82f);
	}, .65f);
	Make(TEXT("shield"), [&](FBuf& B) {
		Slice(B, TEXT("hit_heavy"), 0.f, .18f, .9f, 1.f);
		Slice(B, TEXT("buff"), .015f, .43f, .64f, .91f);
	}, .64f);
	Make(TEXT("flesh"), [&](FBuf& B) {
		Slice(B, TEXT("hit"), 0.f, .18f, .81f, 1.f);
		Slice(B, TEXT("whoosh"), 0.f, .1f, 1.7f, .28f);
	}, .58f);
	Make(TEXT("terrain"), [&](FBuf& B) {
		Slice(B, TEXT("quake"), 0.f, .39f, 1.f, .95f);
		Slice(B, TEXT("hit"), .018f, .13f, .86f, .65f);
	}, .57f);

	// Keep the existing result performances intact underneath the shared seal.
	for (const TCHAR* ResultId : {TEXT("victory"), TEXT("defeat")})
	{
		const bool bWon = FName(ResultId) == TEXT("victory");
		FBuf Mix;
		const float Seconds = Out.FindChecked(FName(ResultId)).Num() / (2.f * SFCueSampleRate);
		Slice(Mix, ResultId, 0.f, Seconds, 1.f, .76f);
		Slice(Mix, bWon ? TEXT("levelup") : TEXT("terrain"), 0.f, bWon ? 1.77f : .39f, 1.f, .84f);
		Out.Add(FName(ResultId), ToPcm(Mix, .61f));
	}
	return Out;
}

// Load short PCM recordings once. Fold stereo to the bank's mono format.
bool DecodeCue(const TArray<uint8>& File, TArray<uint8>& Dest)
{
	FWaveModInfo Info;
	if (File.Num() < 44 || !Info.ReadWaveInfo(File.GetData(), File.Num()) ||
		*Info.pFormatTag != FWaveModInfo::WAVE_INFO_FORMAT_PCM || *Info.pBitsPerSample != 16) return false;
	const int32 Channels = *Info.pChannels;
	const int32 Rate = static_cast<int32>(*Info.pSamplesPerSec);
	if ((Channels != 1 && Channels != 2) || Rate < 8000 || Rate > 96000 || Info.SampleDataSize % (2 * Channels)) return false;
	const int32 Frames = static_cast<int32>(Info.SampleDataSize / (2 * Channels));
	if (Frames < 4 || Frames > Rate * 12) return false;
	const int16* Src = reinterpret_cast<const int16*>(Info.SampleDataStart);
	auto Read = [&](int32 Index) {
		return (float(Src[Index * Channels]) + Src[Index * Channels + Channels - 1]) * .5f;
	};
	const int32 Count = int32(int64(Frames) * SFCueSampleRate / Rate);
	TArray<uint8> Converted;
	Converted.SetNumUninitialized(Count * 2);
	int16* Dst = reinterpret_cast<int16*>(Converted.GetData());
	int32 Peak = 0;
	for (int32 i = 0; i < Count; ++i)
	{
		const double Pos = double(i) * Rate / SFCueSampleRate;
		const int32 J = int32(Pos);
		Dst[i] = int16(FMath::Lerp(Read(J), Read(FMath::Min(J + 1, Frames - 1)), float(Pos - J)));
		Peak = FMath::Max(Peak, FMath::Abs(int32(Dst[i])));
	}
	if (!Peak) return false;
	Dest = MoveTemp(Converted);
	return true;
}
} // namespace

// ------------------------------------------------------------------ component
// The score bus only reads existing PCM. A short queue keeps changes responsive.
struct FSFScoreMixer
{
	struct FTrack
	{
		TArray<uint8> Bytes;
		int32 Frame = 0;
		bool Load(const FString& Path)
		{
			TArray<uint8> File;
			FWaveModInfo Info;
			if (!FFileHelper::LoadFileToArray(File, *Path) || File.Num() < 44 ||
				!Info.ReadWaveInfo(File.GetData(), File.Num()) || *Info.pFormatTag != FWaveModInfo::WAVE_INFO_FORMAT_PCM ||
				*Info.pBitsPerSample != 16 || *Info.pChannels != 2 || *Info.pSamplesPerSec != 48000 ||
				Info.SampleDataSize < 4 || Info.SampleDataSize % 4 || Info.SampleDataSize > 48000*4*180) return false;
			Bytes.Append(Info.SampleDataStart, Info.SampleDataSize);
			return true;
		}
		float Sample(int32 Channel) const
		{
			return reinterpret_cast<const int16*>(Bytes.GetData())[Frame*2+Channel];
		}
		void Advance() { if (++Frame >= Bytes.Num()/4) Frame = 0; }
	};
	FTrack Title, Battle;
	TArray<uint8> Legacy;
	int32 LegacyTick = 0;
	float Blend = 0.f, DesiredBlend = 0.f, Gain = 1.f, DesiredGain = 1.f;
	float Bass[2] = {}, Body[2] = {};
	float Bands[3] = {1.f,1.f,1.f}, Aim[3] = {1.f,1.f,1.f};

	void SetMix(int32 Fire, int32 Ice, int32 Holy, bool bFallen, bool bLast)
	{
		// Broad low, middle and presence bands. No playback-speed changes.
		Aim[0] = 1.f + FMath::Min(Fire, 6)*.04f + (bLast ? .1f : 0.f);
		Aim[1] = 1.f + FMath::Min(Holy, 6)*.035f;
		Aim[2] = 1.f + FMath::Min(Ice, 6)*.045f + (bLast ? .18f : 0.f);
		if (bFallen) { Aim[2] *= .55f; Aim[0] *= .82f; }
	}

	void Read(int16* Out, int32 Frames)
	{
		const bool HasA = !Title.Bytes.IsEmpty(), HasB = !Battle.Bytes.IsEmpty();
		const int32 N = Legacy.Num()/2;
		const int16* Mono = reinterpret_cast<const int16*>(Legacy.GetData());
		for (int32 I = 0; I < Frames; ++I)
		{
			Blend += FMath::Clamp(DesiredBlend - Blend, -1.f/72000, 1.f/72000);
			Gain += FMath::Clamp(DesiredGain - Gain, -1.f/16000, 1.f/16000);
			for (int32 J = 0; J < 3; ++J) Bands[J] += (Aim[J] - Bands[J]) * .00008f;
			float Base = 0.f;
			if (N)
			{
				const int32 P = LegacyTick/3;
				Base = FMath::Lerp(float(Mono[P]), float(Mono[(P+1)%N]), (LegacyTick%3)/3.f);
				LegacyTick = (LegacyTick+2)%(3*N);
			}
			for (int32 C = 0; C < 2; ++C)
			{
				const float A = HasA ? Title.Sample(C) : Base;
				const float B = HasB ? Battle.Sample(C) : Base;
				Bass[C] += .022f*(B - Bass[C]);
				Body[C] += .34f*(B - Body[C]);
				const float Edited = Bass[C]*Bands[0] + (Body[C]-Bass[C])*Bands[1] + (B-Body[C])*Bands[2];
				const float Mixed = FMath::Lerp(A, Edited, Blend) * Gain * .72f;
				Out[2*I+C] = int16(FMath::Clamp(Mixed,-32767.f,32767.f));
			}
			if (HasA && Blend < 1.f) Title.Advance();
			if (HasB && Blend > 0.f) Battle.Advance();
		}
	}
};

namespace
{
FString MusicPath(const FString& Key)
{
	const FString Dir = FPaths::ProjectDir() / TEXT("RawAssets/Audio");
	const FString Named = Dir / (Key + TEXT(".wav"));
	if (FPaths::FileExists(Named)) return Named;
	if (Key == TEXT("title")) return Dir / TEXT("music-64s-cc46400718e8.wav");
	if (Key == TEXT("battle")) return Dir / TEXT("music-80s-57f0b807a544.wav");
	if (Key == TEXT("victory")) return Dir / TEXT("music-4.8s-2328e6b08112.wav");
	if (Key == TEXT("defeat")) return Dir / TEXT("music-4.6s-92fb38a6290a.wav");
	return Named;
}
}

void USFAudioComponent::EnterCombatMusic()
{
	if (Score) Score->DesiredBlend = 1.f;
}

void USFAudioComponent::UpdateScore(int32 Fire, int32 Ice, int32 Holy, bool bFallen, bool bLastEnemy)
{
	if (Score) Score->SetMix(Fire, Ice, Holy, bFallen, bLastEnemy);
}

void USFAudioComponent::FinishCombatMusic()
{
	if (Score) Score->DesiredGain = 0.f;
}

#if !UE_BUILD_SHIPPING
bool USFAudioComponent::HasTrack(int32 Page) const
{
	if (Page >= 7) return IsRecording(Page == 7 ? TEXT("victory") : TEXT("defeat"));
	return Score && !(Page == 0 ? Score->Title.Bytes : Score->Battle.Bytes).IsEmpty();
}

void USFAudioComponent::AdjustMusic(float Change)
{
	MusicVolume = FMath::Clamp(MusicVolume + Change, 0.f, 1.f);
	GConfig->SetFloat(TEXT("Splatfall.Score"), TEXT("Volume"), MusicVolume, GGameUserSettingsIni);
	if (UAudioComponent* PreviewComp = Audition.Get()) PreviewComp->SetVolumeMultiplier(MusicVolume);
}

void USFAudioComponent::BrowseMusic(int32 Step, bool bClose)
{
	if (!Score) return;
	if (UAudioComponent* PreviewComp = Audition.Get()) PreviewComp->Stop();
	Audition.Reset();
	MusicPage = bClose ? -1 : MusicPage < 0 ? 0 : (MusicPage + 9 + Step) % 9;
	if (bClose) GConfig->Flush(false, GGameUserSettingsIni);
	Score->DesiredBlend = MusicPage > 0 && MusicPage < 7 ? 1.f : 0.f;
	Score->DesiredGain = MusicPage >= 7 ? 0.f : 1.f;
	Score->SetMix(MusicPage == 2 ? 6 : 0, MusicPage == 3 ? 6 : 0, MusicPage == 4 ? 6 : 0, MusicPage == 5, MusicPage == 6);
	if (Step == 0 && !bClose)
	{
		Score->LegacyTick = Score->Title.Frame = Score->Battle.Frame = 0;
	}
	if (MusicPage >= 7)
	{
		const FName Key = MusicPage == 7 ? TEXT("victory") : TEXT("defeat");
		LastPlayed.Remove(Key);
		Play(Key, MusicVolume, 0.f);
	}
}
#endif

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
	MusicWave->SetSampleRate(48000);
	MusicWave->NumChannels = 2;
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
	// Optional spell recordings share the existing gain controls and F7 browser.
	TArray<FString> SpellFiles;
	IFileManager::Get().FindFiles(SpellFiles, *(FPaths::ProjectDir() / TEXT("RawAssets/Audio/spell_*.wav")), true, false);
	for (const FString& Filename : SpellFiles)
		Pcm.Add(FName(*FPaths::GetBaseFilename(Filename)));
	for (auto& Pair : Pcm)
	{
		const FString Key = Pair.Key.ToString().ToLower();
		// Preserve authored defaults, including a deliberate mute.
		float Gain = 1.f;
		if (GConfig->GetFloat(TEXT("Splatfall.CueGain"), *Key, Gain, GGameUserSettingsIni))
			Gains.Add(Pair.Key, FMath::Clamp(Gain, 0.f, 1.25f));
		const FString Path = MusicPath(Key);
		if (!FPaths::FileExists(Path)) continue;
		TArray<uint8> File;
		if (FFileHelper::LoadFileToArray(File, *Path) && DecodeCue(File, Pair.Value))
		{
			Recordings.Add(Pair.Key);
		}
		else { UE_LOG(LogTemp, Warning, TEXT("Invalid PCM cue %s, keeping default"), *Key); }
	}
	// Invalid optional files have no synthesized entry of their own.
	for (auto It = Pcm.CreateIterator(); It; ++It)
		if (It.Value().IsEmpty()) It.RemoveCurrent();
#if !UE_BUILD_SHIPPING
	Pcm.GetKeys(CueList);
	CueList.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
	CueIndex = FMath::Max(0, CueList.IndexOfByKey(FName(TEXT("levelup"))));
#endif
	Score = MakeShared<FSFScoreMixer>();
	float Stored = MusicVolume;
	if (GConfig->GetFloat(TEXT("Splatfall.Score"), TEXT("Volume"), Stored, GGameUserSettingsIni))
		MusicVolume = FMath::Clamp(Stored, 0.f, 1.f);
	const bool HasTitle = Score->Title.Load(MusicPath(TEXT("title")));
	const bool HasBattle = Score->Battle.Load(MusicPath(TEXT("battle")));
	if (!HasTitle || !HasBattle) Score->Legacy = RenderMusic();
	UE_LOG(LogTemp, Log, TEXT("Splatfall audio: %d cues, title WAV=%d battle WAV=%d in %.0f ms"), Pcm.Num(), HasTitle, HasBattle, (FPlatformTime::Seconds() - T0)*1000.);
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
	if (!MusicWave || !Score) return;
	// Queue about 200 ms of interleaved stereo. Never spin on a draining audio thread.
	const int32 Missing = 9600 - MusicWave->GetAvailableAudioByteCount()/4;
	if (Missing < 1024) return;
	TArray<int16> Block;
	Block.SetNumUninitialized(Missing * 2);
	Score->Read(Block.GetData(), Missing);
	MusicWave->QueueAudio(reinterpret_cast<uint8*>(Block.GetData()), Missing * 4);
}

void USFAudioComponent::Play(FName Id, float Volume, float PitchJitter, float FitSeconds, float Rate)
{
#if !UE_BUILD_SHIPPING
	if (bSoundLab && PitchJitter != 0.f) return;
#endif
	if (const float* Gain = Gains.Find(Id)) Volume *= *Gain;
	if (Volume <= 0.f) return;
	const TArray<uint8>* Data = Pcm.Find(Id);
	if (!Data || Data->Num() == 0 || !GetWorld()) return;

	const double Now = FPlatformTime::Seconds();
	const double Interval = Id == TEXT("menu_move") ? .065 : (Id == TEXT("menu_denied") ? .18 : .03);
	if (const double* Last = LastPlayed.Find(Id); Last && Now - *Last < Interval) return;
	if (Id == TEXT("levelup") && Now >= DuckUntil) DuckMusic(.48f, 1.25f);
	LastPlayed.Add(Id, Now);

	USoundWaveProcedural* W = MakeWave();
	W->QueueAudio(Data->GetData(), Data->Num());
	// Fit the complete charge (including rank layers) to the visual wind-up.
	const float Pitch = Rate != 1.f ? FMath::Clamp(Rate,.25f,4.f) : FitSeconds > 0.f
		? FMath::Clamp(Data->Num() / (2.f * SFCueSampleRate * FitSeconds), .25f, 4.f)
		: Recordings.Contains(Id) || Id == TEXT("victory") || Id == TEXT("defeat")
		? 1.f : 1.f + FMath::FRandRange(-PitchJitter, PitchJitter);
	UAudioComponent* C = UGameplayStatics::CreateSound2D(this, W, Volume * SfxVolume, Pitch, 0.f, nullptr, false, true);
	if (!C) return;
	C->bIsUISound = true;
#if !UE_BUILD_SHIPPING
	if (bSoundLab || MusicPage >= 7) Audition = C;
#endif
	C->Play();
	// a procedural wave never ends by itself, so stop it once its samples have played
	Live.Add({C, Now + Data->Num() / 2.0 / SFCueSampleRate / Pitch + .15});
}

void USFAudioComponent::SpellImpact(const FString& AbilityId, const FString& Job, int32 Rank)
{
	const auto* Style = sf::StyleFor(TCHAR_TO_UTF8(*AbilityId), TCHAR_TO_UTF8(*Job));
	if (!Style) return;
	const int32 Tier = FMath::Clamp(Rank,1,3)-1;
	const FName Impact(*FString::Printf(TEXT("spell_%s_hit_%d"), UTF8_TO_TCHAR(Style->id), Tier + 1));
	if (Recordings.Contains(Impact))
	{
		if (Tier == 2 && FPlatformTime::Seconds() >= DuckUntil && SfxVolume > 0.f && Gains.FindRef(Impact, 1.f) > 0.f)
			DuckMusic(.68f, .24f);
		Play(Impact, .84f, .02f, 0.f, FMath::FRandRange(.98f, 1.02f));
		return;
	}
	// Missing or invalid WAV: retain the two-layer synthesized impact.
	static constexpr float BodyRate[] = {1.16f, 1.f, .79f};
	static constexpr float EdgeRate[] = {.92f, 1.16f, 1.42f};
	static constexpr float EdgeGain[] = {.25f, .42f, .58f};
	Play(FName(UTF8_TO_TCHAR(Style->body)), .72f, 0.f, 0.f, BodyRate[Tier]);
	Play(FName(UTF8_TO_TCHAR(Style->accent)), EdgeGain[Tier], 0.f, 0.f, EdgeRate[Tier]);
}

void USFAudioComponent::CastCue(const FString& AbilityId, const FString& Job, int32 Rank, bool bPhysical, bool bHoly, float ChargeSeconds)
{
	FString Key = bPhysical ? TEXT("whoosh") : bHoly ? TEXT("charge_holy") : TEXT("charge");
	if (Rank >= 2) Key += Rank >= 3 ? TEXT("_3") : TEXT("_2");
	const float Speed = FMath::Max(.01f, UGameplayStatics::GetGlobalTimeDilation(this));
	if (const auto* Style = sf::StyleFor(TCHAR_TO_UTF8(*AbilityId), TCHAR_TO_UTF8(*Job)))
	{
		const FName Windup(*FString::Printf(TEXT("spell_%s_cast"), UTF8_TO_TCHAR(Style->id)));
		if (Recordings.Contains(Windup))
		{
			const float Duration = ChargeSeconds > 0.f ? ChargeSeconds / Speed : .28f;
			Play(Windup, .46f + .05f * FMath::Clamp(Rank, 1, 3), .02f, Duration);
			return;
		}
	}
	Play(FName(*Key), .8f, .04f, bPhysical ? 0.f : ChargeSeconds / Speed);
}

#if !UE_BUILD_SHIPPING
float USFAudioComponent::CueSeconds(FName Id) const
{
	const auto* Data = Pcm.Find(Id);
	return Data ? Data->Num() / (2.f * SFCueSampleRate) : 0.f;
}

void USFAudioComponent::ToggleLab()
{
	if (CueList.IsEmpty()) return;
	bSoundLab = !bSoundLab;
	if (UAudioComponent* ActivePreview = Audition.Get()) ActivePreview->Stop();
	Audition.Reset();
	if (!bSoundLab)
	{
		LastPlayed.Reset();
		DuckTarget = Duck = 1.f;
		DuckUntil = 0.;
		GConfig->Flush(false, GGameUserSettingsIni);
	}
}

void USFAudioComponent::Preview(int32 Step, float GainDelta, bool bReset)
{
	if (!bSoundLab || CueList.IsEmpty()) return;
	if (UAudioComponent* ActivePreview = Audition.Get()) ActivePreview->Stop();
	CueIndex = (CueIndex + Step + CueList.Num()) % CueList.Num();
	const FName Key = CueList[CueIndex];
	if (bReset || GainDelta != 0.f)
	{
		const float Gain = bReset ? 1.f : FMath::Clamp(FMath::RoundToFloat((CueGain(Key) + GainDelta) * 20.f) / 20.f, 0.f, 1.25f);
		Gains.Add(Key, Gain);
		GConfig->SetFloat(TEXT("Splatfall.CueGain"), *Key.ToString().ToLower(), Gain, GGameUserSettingsIni);
	}
	LastPlayed.Remove(Key);
	Play(Key, 1.f, 0.f);
}
#endif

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
#if !UE_BUILD_SHIPPING
	if (MusicPage >= 0) { if (MusicComp) MusicComp->SetVolumeMultiplier(FMath::Max(.0001f, MusicVolume)); return; }
	if (bSoundLab) { if (MusicComp) MusicComp->SetVolumeMultiplier(.0001f); return; }
#endif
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
		TEXT("menu_denied"), TEXT("turn_ally"), TEXT("turn_enemy"), TEXT("levelup"), TEXT("victory"), TEXT("defeat"),
		TEXT("armor"), TEXT("shield"), TEXT("flesh"), TEXT("terrain"), TEXT("whoosh"), TEXT("whoosh_2"), TEXT("whoosh_3"),
		TEXT("charge"), TEXT("charge_2"), TEXT("charge_3"), TEXT("charge_holy"), TEXT("charge_holy_2"), TEXT("charge_holy_3")})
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
	for (const TCHAR* Family : {TEXT("whoosh"), TEXT("charge"), TEXT("charge_holy")})
	{
		const FString Key(Family);
		const auto& First = Clips.FindChecked(FName(Family));
		const auto& Second = Clips.FindChecked(FName(*(Key + TEXT("_2"))));
		const auto& Third = Clips.FindChecked(FName(*(Key + TEXT("_3"))));
		TestTrue(Key, First != Second && Second != Third && First != Third);
	}
	TArray<uint8> Invalid, Fallback = Clips.FindChecked(TEXT("victory"));
	TestFalse(TEXT("Reject empty audio"), DecodeCue(Invalid, Fallback));
	TestTrue(TEXT("Preserve result"), Fallback == Clips.FindChecked(TEXT("victory")));
	// Wrap an existing effect as stereo PCM to exercise the same path as a recorded result.
	const auto& Source = Clips.FindChecked(TEXT("menu_move"));
	TArray<uint8> Wave;
	auto Append = [&Wave](const void* Ptr, int32 Size) { Wave.Append(static_cast<const uint8*>(Ptr), Size); };
	auto Word = [&](uint32 N) { Append(&N, 4); };
	auto Half = [&](uint16 N) { Append(&N, 2); };
	Append("RIFF", 4); Word(36 + Source.Num()*2); Append("WAVEfmt ", 8); Word(16);
	Half(1); Half(2); Word(48000); Word(192000); Half(4); Half(16);
	Append("data", 4); Word(Source.Num()*2);
	for (int32 i = 0; i < Source.Num(); i += 2)
	{
		Append(Source.GetData()+i, 2);
		Append(Source.GetData()+i, 2);
	}
	TArray<uint8> Loaded;
	TestTrue(TEXT("Read stereo WAV"), DecodeCue(Wave, Loaded));
	FSFScoreMixer Mixer;
	Mixer.Legacy = Source;
	Mixer.Battle.Bytes.Append(Wave.GetData()+44, Wave.Num()-44);
	Mixer.SetMix(6, 0, 0, false, false);
	TestTrue(TEXT("Fire emphasizes low band"), Mixer.Aim[0] > 1.f);
	Mixer.SetMix(0, 6, 0, false, false);
	TestTrue(TEXT("Ice adds presence"), Mixer.Aim[2] > 1.f);
	Mixer.SetMix(0, 0, 6, false, false);
	TestTrue(TEXT("Holy emphasizes body"), Mixer.Aim[1] > 1.f);
	Mixer.SetMix(0, 0, 0, true, false);
	TestTrue(TEXT("Loss softens treble"), Mixer.Aim[2] < 1.f);
	Mixer.SetMix(0, 0, 0, false, true);
	TestTrue(TEXT("Final enemy increases presence"), Mixer.Aim[2] > 1.f);
	TArray<int16> Block;
	Block.SetNumUninitialized(160000);
	Mixer.DesiredBlend = 1.f;
	Mixer.Read(Block.GetData(), 80000);
	TestTrue(TEXT("Crossfade completes and loop wraps"), Mixer.Blend == 1.f && Mixer.Battle.Frame == 80000 % (Source.Num()/2));
	Mixer.DesiredGain = 0.f;
	Mixer.Read(Block.GetData(), 20000);
	TestTrue(TEXT("Result leaves room for stinger"), Mixer.Gain == 0.f && Block[39999] == 0);
	TestEqual(TEXT("48 to 32 kHz mono"), Loaded.Num(), (Source.Num()/3)*2);
#if !UE_BUILD_SHIPPING
	USFAudioComponent* Bank = NewObject<USFAudioComponent>();
	Bank->CueList = {FName(TEXT("menu_move")), FName(TEXT("shield"))};
	Bank->ToggleLab();
	TestTrue(TEXT("Lab opens"), Bank->bSoundLab);
	Bank->Preview(-1, 0.f, false);
	TestEqual(TEXT("Wrap up"), Bank->CueIndex, 1);
	Bank->Preview(1, 0.f, false);
	TestEqual(TEXT("Wrap down"), Bank->CueIndex, 0);
	Bank->ToggleLab();
	TestFalse(TEXT("Lab closes"), Bank->bSoundLab);
#endif
	return !HasAnyErrors();
}
#endif
