#pragma once

#include "CoreMinimal.h"
#include <string>

class UTexture2D;

// Art read from RawAssets/ at runtime, and the HUD's colours. Files are loaded once and kept.
namespace SFArt
{
inline FString ToStr(const std::string& In) { return FString(UTF8_TO_TCHAR(In.c_str())); }

// palette, sampled from the remaster: charcoal panels, parchment type, muted gold, green height digits
inline const FLinearColor Ink(.035f, .038f, .045f);
inline const FLinearColor Parch(.93f, .9f, .82f), ParchDim(.66f, .64f, .58f), Grey(.45f, .45f, .44f);
inline const FLinearColor Gold(.95f, .76f, .3f), GoldDeep(.55f, .4f, .12f);
inline const FLinearColor Ally(.38f, .72f, 1.f), Foe(1.f, .36f, .3f);
inline const FLinearColor HpA(.36f, .62f, .16f), HpB(.62f, .86f, .3f);
inline const FLinearColor MpA(.78f, .38f, .32f), MpB(.95f, .66f, .52f);
inline const FLinearColor CtA(.62f, .46f, .12f), CtB(.95f, .78f, .3f);
inline const FLinearColor HeightGreen(.2f, .72f, .45f);

inline FLinearColor ClassColor(const std::string& Cls)
{
	if (Cls == "knight") return FLinearColor(.3f, .42f, .7f);
	if (Cls == "mage") return FLinearColor(.45f, .28f, .66f);
	if (Cls == "cleric") return FLinearColor(.75f, .66f, .4f);
	if (Cls == "goblin") return FLinearColor(.32f, .55f, .28f);
	if (Cls == "brute") return FLinearColor(.6f, .3f, .22f);
	if (Cls == "hexer") return FLinearColor(.38f, .2f, .5f);
	return FLinearColor(.45f, .45f, .5f);
}
inline FLinearColor WithA(FLinearColor C, float A)
{
	C.A = A;
	return C;
}

UTexture2D* Load(const FString& RelPath, bool bPixelArt); // null if the file isn't there
inline UTexture2D* Portrait(const FString& Name) { return Load(TEXT("Portraits/") + Name, true); }
inline UTexture2D* FullPortrait(const FString& Name) { return Load(TEXT("Portraits_full/") + Name, false); }
inline UTexture2D* Icon(const FString& Id) { return Load(TEXT("Icons/") + Id, false); }
inline UTexture2D* ItemIcon(const FString& Id) { return Load(TEXT("Icons/Items/") + Id, false); }

// Character sprite sheets: RawAssets/Sprites/<class>.png, baked by Tools/bake_sprites.py.
// 8 x 6 cells; frames 0-23 face the camera, 24-47 face away, both turned to the right.
constexpr int32 SheetCell = 144, SheetCols = 8, SheetRows = 6, SheetFoot = 14, SheetBack = 24;
struct FSheet
{
	UTexture2D* Tex = nullptr;
	TArray<FColor> Px; // the same pixels on the CPU, for dissolving into splats
};
const FSheet* Sprites(const std::string& Cls); // null if that class has no sheet
} // namespace SFArt
