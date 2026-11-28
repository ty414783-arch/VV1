#pragma once

#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace VVRenderProfile
{
	/**
	 * Set by AVVGameMode::StartPlay(), i.e. whenever the game is actually being played -
	 * Play In Editor included.
	 *
	 * This used to be "!GIsEditor", so the tuned profile only ever ran in a packaged build.
	 * Testing in PIE therefore rendered the world at full quality with no TSR downscale and
	 * no per-instance foliage LOD, which is why the horizon view crawled in the editor.
	 */
	inline bool& GameProfileFlag()
	{
		static bool bEnabled = false;
		return bEnabled;
	}

	inline void EnableGameProfile()
	{
		GameProfileFlag() = true;
	}

	inline bool IsFullQualityRequested()
	{
		return FParse::Param(FCommandLine::Get(), TEXT("VVFullQuality"));
	}

	inline bool IsOptimized()
	{
		return GameProfileFlag() && !IsFullQualityRequested();
	}

	inline void SetAndLog(const TCHAR* Name, float Value)
	{
		if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			// SetByGameSetting, not SetByGameOverride: AVVGameMode applies this profile and then
			// applies the quality preset, and the preset must be able to lower the settings that
			// cost frame time (screen percentage, Lumen). With GameOverride the preset's values
			// were silently rejected, so every preset rendered identically.
			Variable->Set(Value, ECVF_SetByGameSetting);
			UE_LOG(LogTemp, Display, TEXT("VVRender R3: %s=%s (requested %.3f)"),
				Name, *Variable->GetString(), Value);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("VVRender R3: unavailable CVar %s"), Name);
		}
	}

	inline void Apply()
	{
		if (!IsOptimized())
		{
			UE_LOG(LogTemp, Display, TEXT("VVRender R3: original rendering profile (-VVFullQuality or not in game)"));
			return;
		}

		float RenderScale = 67.f;
		FParse::Value(FCommandLine::Get(), TEXT("VVRenderScale="), RenderScale);
		RenderScale = FMath::Clamp(RenderScale, 50.f, 100.f);

		// TSR reconstructs the scene; UI, textures, forest density and horizon stay intact.
		SetAndLog(TEXT("r.DynamicRes.OperationMode"), 0);
		SetAndLog(TEXT("r.AntiAliasingMethod"), 4);
		SetAndLog(TEXT("r.ScreenPercentage"), RenderScale);
		SetAndLog(TEXT("r.TSR.History.ScreenPercentage"), 100);
		SetAndLog(TEXT("r.TSR.ShadingRejection.Flickering"), 1);

		// Keep Lumen lighting and water reflections; skip barely visible leaf reflections.
		SetAndLog(TEXT("r.Lumen.DiffuseIndirect.Allow"), 1);
		SetAndLog(TEXT("r.Lumen.Reflections.Allow"), 1);
		SetAndLog(TEXT("r.Lumen.Reflections.DownsampleFactor"), 2);
		SetAndLog(TEXT("r.Lumen.Reflections.MaxRoughnessToTraceForFoliage"), 0);

		// The horizon is mostly water and distant foliage. Water keeps its waves and Lumen
		// reflections, but stops paying for a full-res refraction/reflection pass on every
		// grazing-angle pixel. The water shadow/cloud-shadow permutations are project
		// settings in DefaultEngine.ini instead: flipping a permutation CVar at runtime
		// forces a water shader recompile, which is a stall, not a saving.
		SetAndLog(TEXT("r.Water.SingleLayer.RefractionDownsampleFactor"), 2);
		SetAndLog(TEXT("r.Water.SingleLayer.Reflection.DownsampleFactor"), 2);

		// Per-instance LOD selection on the GPU: hundreds of palms/pines stop drawing LOD0
		// at 900 m when they are two pixels tall on screen.
		SetAndLog(TEXT("r.InstancedStaticMeshes.GpuLod"), 1);

		UE_LOG(LogTemp, Display,
			TEXT("VVRender R3: Lumen GI/reflections retained; TSR %.1f%%; GPU foliage LOD; water reflection/refraction downsampled"),
			RenderScale);
	}
}
