#pragma once

// Three monochrome 8x8 flipbooks share RGB, generated once per Ridge board.
// R is a rolling fire tongue, G a crystal flare, B expanding rain rings.
namespace SFRidge
{
inline UTexture2D* Frames()
{
	constexpr int32 Side=48, Width=Side*8;
	auto* Tex=UTexture2D::CreateTransient(Width,Width,PF_B8G8R8A8);
	if (!Tex) return nullptr;
	Tex->Filter=TF_Bilinear;
	auto& Bulk=Tex->GetPlatformData()->Mips[0].BulkData;
	auto* Pixels=static_cast<FColor*>(Bulk.Lock(LOCK_READ_WRITE));
	for (int32 Frame=0; Frame<64; ++Frame)
	{
		const float T=Frame/64.f, A=2*PI*T;
		for (int32 J=0; J<Side; ++J)
		for (int32 I=0; I<Side; ++I)
		{
			const float X=2*(I+.5f)/Side-1, Y=2*(J+.5f)/Side-1;
			const float H=(1-Y)*.5f;
			const float Sway=H*(.25f*FMath::Sin(A*2-H*8)+.14f*FMath::Sin(3*A-H*13));
			const float Body=(1-H)*(.55f+.16f*FMath::Cos(12*H-2*A));
			const float Flame=FMath::Clamp((Body-FMath::Abs(X-Sway))*5.f,0.f,1.f)
				*FMath::SmoothStep(0.f,.13f,H)*(1-FMath::SmoothStep(.74f,1.f,H));
			const float D=FMath::Sqrt(X*X+Y*Y);
			const float Star=FMath::Clamp(1-FMath::Min(FMath::Abs(X),FMath::Abs(Y))*19.f,0.f,1.f);
			const float Glint=FMath::Square(FMath::Max(0.f,FMath::Sin(A)))*FMath::Max(0.f,1-D)*(Star+.45f*FMath::Exp(-14*D*D));
			const float Ring=(1-T)*FMath::Clamp(1-FMath::Abs(D-.87f*T)*17.f,0.f,1.f);
			Pixels[(Frame/8*Side+J)*Width+Frame%8*Side+I]=FLinearColor(Flame,Glint,Ring).ToFColorSRGB();
		}
	}
	Bulk.Unlock();
	Tex->UpdateResource();
	return Tex;
}
}
