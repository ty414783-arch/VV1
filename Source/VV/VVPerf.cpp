#include "VVPerf.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "VVEndlessRoad.h"

namespace
{
	VVPerf::EPreset GCurrentPreset = VVPerf::EPreset::Medium;

	void SetCVar(const TCHAR* Name, float Value)
	{
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			CVar->Set(Value, ECVF_SetByGameSetting);
		}
	}

	/**
	 * Vegetation budget, which is where the frame time actually goes.
	 *
	 * Measured at the horizon on an RTX 3060: 63.4 ms with the instanced flora, 11.6 ms with
	 * it hidden. Every other subsystem (water, terrain, rain, skeletal wildlife, Lumen GI and
	 * reflections, shadows, clouds, fog, Nanite, TSR, AO/bloom) changed the frame time by less
	 * than 2 ms each. So a preset that does not touch foliage density and draw distance is
	 * not really a performance preset.
	 *
	 * These are read by AVVEndlessRoad when it builds the flora pools, so the preset must be
	 * applied before the world is initialized - which is what AVVGameMode::StartPlay does.
	 */
	void ApplyFoliageBudget(float Density, float Distance, float LodScale, int32 VergeClumps)
	{
		SetCVar(TEXT("vv.FloraDensity"), Density);
		SetCVar(TEXT("vv.FloraDistance"), Distance);
		SetCVar(TEXT("vv.FloraLodScale"), LodScale);
		SetCVar(TEXT("vv.FloraVerge"), static_cast<float>(VergeClumps));
		UE_LOG(LogTemp, Display, TEXT("VVPerf: foliage density=%.2f distance=%.2f lod=%.2f verge=%d"),
			Density, Distance, LodScale, VergeClumps);
	}

	/**
	 * View radius in 400 m cells per preset.
	 *
	 * 3 cells = 1.2 km of instanced vegetation around the player. The multi-kilometre
	 * horizon is delivered by the macro silhouette mesh and the imposter tier, not by
	 * instanced geometry: a masked clump is sub-pixel long before 1 km, so drawing it
	 * there is pure cost. Raising this is the single most expensive thing a preset can do.
	 */
	int32 ViewCellsForPreset(VVPerf::EPreset Preset)
	{
		switch (Preset)
		{
		case VVPerf::EPreset::Potato: return 3;
		case VVPerf::EPreset::Low:    return 6;
		case VVPerf::EPreset::Medium: return 7;
		case VVPerf::EPreset::High:   return 8;
		case VVPerf::EPreset::Ultra:  return 9;
		default:                      return 7;
		}
	}

	/** Everything the sweep needs to switch on and off. Collected once at sweep start. */
	struct FSweepTargets
	{
		TArray<TWeakObjectPtr<UPrimitiveComponent>> Foliage;
		TArray<TWeakObjectPtr<UPrimitiveComponent>> Water;
		TArray<TWeakObjectPtr<UPrimitiveComponent>> Ground;
		TArray<TWeakObjectPtr<UPrimitiveComponent>> Road;
		TArray<TWeakObjectPtr<UPrimitiveComponent>> Rain;
		TArray<TWeakObjectPtr<UPrimitiveComponent>> Skeletal;
		TArray<TWeakObjectPtr<UPrimitiveComponent>> All;
	};

	FString MaterialNameOf(UPrimitiveComponent* Comp)
	{
		if (!Comp)
		{
			return FString();
		}
		const UMaterialInterface* Mat = Comp->GetMaterial(0);
		return Mat ? Mat->GetName() : FString();
	}

	FString MeshNameOf(UPrimitiveComponent* Comp)
	{
		if (const UInstancedStaticMeshComponent* ISM = Cast<UInstancedStaticMeshComponent>(Comp))
		{
			const UStaticMesh* Mesh = ISM->GetStaticMesh();
			return Mesh ? Mesh->GetName() : FString();
		}
		return FString();
	}

	FSweepTargets CollectTargets(UWorld* World)
	{
		FSweepTargets Out;
		if (!World)
		{
			return Out;
		}

		auto AddUnique = [&Out](TArray<TWeakObjectPtr<UPrimitiveComponent>>& Bucket, UPrimitiveComponent* Comp)
		{
			if (!Comp)
			{
				return;
			}
			Bucket.Add(Comp);
			Out.All.AddUnique(Comp);
		};

		for (TActorIterator<AVVEndlessRoad> It(World); It; ++It)
		{
			AVVEndlessRoad* RoadActor = *It;
			if (!RoadActor)
			{
				continue;
			}

			TArray<UInstancedStaticMeshComponent*> ISMs;
			RoadActor->GetComponents<UInstancedStaticMeshComponent>(ISMs);
			for (UInstancedStaticMeshComponent* ISM : ISMs)
			{
				// Rain streaks are the only instanced cubes; everything else is vegetation
				// or street furniture.
				if (MeshNameOf(ISM).Contains(TEXT("Cube")))
				{
					AddUnique(Out.Rain, ISM);
				}
				else
				{
					AddUnique(Out.Foliage, ISM);
				}
			}

			TArray<UProceduralMeshComponent*> Procs;
			RoadActor->GetComponents<UProceduralMeshComponent>(Procs);
			for (UProceduralMeshComponent* Proc : Procs)
			{
				const FString Mat = MaterialNameOf(Proc);
				if (Mat.Contains(TEXT("Water")) || Mat.Contains(TEXT("Ocean")))
				{
					AddUnique(Out.Water, Proc);
				}
				else if (Mat.Contains(TEXT("Terrain")))
				{
					AddUnique(Out.Ground, Proc);
				}
				else
				{
					AddUnique(Out.Road, Proc);
				}
			}
		}

		for (TActorIterator<AActor> It(World); It; ++It)
		{
			TArray<USkeletalMeshComponent*> Skeletal;
			It->GetComponents<USkeletalMeshComponent>(Skeletal);
			for (USkeletalMeshComponent* Skel : Skeletal)
			{
				AddUnique(Out.Skeletal, Skel);
			}
		}

		return Out;
	}

	void SetBucketVisible(TArray<TWeakObjectPtr<UPrimitiveComponent>>& Bucket, bool bVisible)
	{
		for (const TWeakObjectPtr<UPrimitiveComponent>& Weak : Bucket)
		{
			if (UPrimitiveComponent* Comp = Weak.Get())
			{
				Comp->SetVisibility(bVisible, true);
			}
		}
	}

	void ShowEverything(FSweepTargets& Targets)
	{
		for (const TWeakObjectPtr<UPrimitiveComponent>& Weak : Targets.All)
		{
			if (UPrimitiveComponent* Comp = Weak.Get())
			{
				Comp->SetVisibility(true, true);
			}
		}
	}

	// ---------------------------------------------------------------- sweep state

	enum class EStageAction : uint8
	{
		Baseline,
		CVar,
		HideFoliage,
		HideWater,
		HideGround,
		HideSkeletal,
		HideRain,
		HideAllGeometry
	};

	struct FSweepStage
	{
		const TCHAR* Name = TEXT("");
		EStageAction Action = EStageAction::Baseline;
		const TCHAR* CVarName = nullptr;
		float CVarValue = 0.f;
	};

	const FSweepStage GSweepStages[] =
	{
		{ TEXT("baseline") },
		{ TEXT("no_volumetric_fog"),      EStageAction::CVar, TEXT("r.VolumetricFog"), 0.f },
		{ TEXT("no_volumetric_clouds"),   EStageAction::CVar, TEXT("r.VolumetricCloud"), 0.f },
		{ TEXT("no_lumen_gi"),            EStageAction::CVar, TEXT("r.DynamicGlobalIlluminationMethod"), 0.f },
		{ TEXT("no_lumen_reflections"),   EStageAction::CVar, TEXT("r.ReflectionMethod"), 0.f },
		{ TEXT("no_dynamic_shadows"),     EStageAction::CVar, TEXT("r.Shadow.Virtual.Enable"), 0.f },
		{ TEXT("hide_foliage"),           EStageAction::HideFoliage },
		{ TEXT("hide_water"),             EStageAction::HideWater },
		{ TEXT("hide_ground"),            EStageAction::HideGround },
		{ TEXT("hide_skeletal"),          EStageAction::HideSkeletal },
		{ TEXT("hide_rain"),              EStageAction::HideRain },
		{ TEXT("hide_all_geometry"),      EStageAction::HideAllGeometry },
		{ TEXT("screen_percentage_50"),   EStageAction::CVar, TEXT("r.ScreenPercentage"), 50.f },
		{ TEXT("nanite_off"),             EStageAction::CVar, TEXT("r.Nanite"), 0.f },
	};

	constexpr float GSweepSettleSeconds = 1.5f;
	constexpr float GSweepMeasureSeconds = 2.5f;
	constexpr int32 GSweepMinSamples = 20;

	struct FSweepState
	{
		bool bActive = false;
		int32 StageIndex = 0;
		float Elapsed = 0.f;
		bool bMeasuring = false;
		TArray<float> Samples;
		TArray<FString> Report;
		FSweepTargets Targets;
	};

	FSweepState GSweep;

	FString ReportPath()
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("VVPerf"), TEXT("sweep.txt"));
	}

	void WriteReport()
	{
		const FString Path = ReportPath();
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
		FFileHelper::SaveStringArrayToFile(GSweep.Report, *Path);
		UE_LOG(LogTemp, Display, TEXT("VVPerf: sweep written to %s"), *Path);
	}

	void ApplyStage(UWorld* World, const FSweepStage& Stage)
	{
		ShowEverything(GSweep.Targets);

		switch (Stage.Action)
		{
		case EStageAction::Baseline:
			VVPerf::ApplyPreset(VVPerf::GetCurrentPreset());
			break;
		case EStageAction::CVar:
			if (Stage.CVarName)
			{
				SetCVar(Stage.CVarName, Stage.CVarValue);
			}
			break;
		case EStageAction::HideFoliage:
			SetBucketVisible(GSweep.Targets.Foliage, false);
			break;
		case EStageAction::HideWater:
			SetBucketVisible(GSweep.Targets.Water, false);
			break;
		case EStageAction::HideGround:
			SetBucketVisible(GSweep.Targets.Ground, false);
			SetBucketVisible(GSweep.Targets.Road, false);
			break;
		case EStageAction::HideSkeletal:
			SetBucketVisible(GSweep.Targets.Skeletal, false);
			break;
		case EStageAction::HideRain:
			SetBucketVisible(GSweep.Targets.Rain, false);
			break;
		case EStageAction::HideAllGeometry:
			SetBucketVisible(GSweep.Targets.Foliage, false);
			SetBucketVisible(GSweep.Targets.Water, false);
			SetBucketVisible(GSweep.Targets.Ground, false);
			SetBucketVisible(GSweep.Targets.Road, false);
			SetBucketVisible(GSweep.Targets.Skeletal, false);
			break;
		}

		UE_LOG(LogTemp, Display, TEXT("VVPerf: stage %d/%d = %s"),
			GSweep.StageIndex + 1, UE_ARRAY_COUNT(GSweepStages), Stage.Name);
	}

	float Median(TArray<float>& Values)
	{
		if (Values.IsEmpty())
		{
			return 0.f;
		}
		Values.Sort();
		return Values[Values.Num() / 2];
	}
}

namespace VVPerf
{
	const TCHAR* GetPresetName(EPreset Preset)
	{
		switch (Preset)
		{
		case EPreset::Potato: return TEXT("Potato");
		case EPreset::Low:    return TEXT("Low");
		case EPreset::Medium: return TEXT("Medium");
		case EPreset::High:   return TEXT("High");
		case EPreset::Ultra:  return TEXT("Ultra");
		default:              return TEXT("Unknown");
		}
	}

	FString GetPresetLabel(EPreset Preset)
	{
		return FString::Printf(TEXT("%s (%d FPS)"), GetPresetName(Preset),
			FMath::RoundToInt(GetMedianFrameMs() > 0.f ? 1000.f / GetMedianFrameMs() : 0.f));
	}

	EPreset GetCurrentPreset()
	{
		return GCurrentPreset;
	}

	EPreset DetectPreset()
	{
		const FString Gpu = FPlatformMisc::GetPrimaryGPUBrand().ToLower();

		// A 3060-class card should not need Potato; it needs the preset that actually
		// reaches a playable frame time, which is what the sweep is for.
		if (Gpu.Contains(TEXT("rtx 50")) || Gpu.Contains(TEXT("rtx 40")) || Gpu.Contains(TEXT("rx 7")))
		{
			return EPreset::High;
		}
		if (Gpu.Contains(TEXT("rtx")) || Gpu.Contains(TEXT("rx 6")) || Gpu.Contains(TEXT("rx 5")))
		{
			return EPreset::Medium;
		}
		if (Gpu.Contains(TEXT("gtx")) || Gpu.Contains(TEXT("arc")))
		{
			return EPreset::Low;
		}
		return EPreset::Low;
	}

	bool ParsePresetFromCommandLine(EPreset& OutPreset)
	{
		FString Value;
		if (!FParse::Value(FCommandLine::Get(), TEXT("VVQuality="), Value))
		{
			return false;
		}
		for (uint8 i = 0; i < static_cast<uint8>(EPreset::Count); ++i)
		{
			const EPreset Candidate = static_cast<EPreset>(i);
			if (Value.Equals(GetPresetName(Candidate), ESearchCase::IgnoreCase))
			{
				OutPreset = Candidate;
				return true;
			}
		}
		return false;
	}

	void ApplyPreset(EPreset Preset)
	{
		GCurrentPreset = Preset;

		// Foliage first: it is the only subsystem with a measurable share of the frame time.
		switch (Preset)
		{
		case EPreset::Potato:
			ApplyFoliageBudget(0.45f, 1.15f, 0.55f, 0);
			break;
		case EPreset::Low:
			ApplyFoliageBudget(0.65f, 1.50f, 0.75f, 1);
			break;
		case EPreset::Medium:
		default:
			ApplyFoliageBudget(0.85f, 1.70f, 0.85f, 1);
			break;
		case EPreset::High:
			ApplyFoliageBudget(1.05f, 1.90f, 0.95f, 2);
			break;
		case EPreset::Ultra:
			ApplyFoliageBudget(1.25f, 2.00f, 1.00f, 2);
			break;
		}

		// Shared: TSR is the cheapest way to keep a clean image while rendering fewer pixels.
		SetCVar(TEXT("r.DynamicRes.OperationMode"), 0);
		SetCVar(TEXT("r.ScreenPercentage"), 67.f);
		SetCVar(TEXT("r.TSR.History.ScreenPercentage"), 100.f);

		switch (Preset)
		{
		case EPreset::Potato:
			SetCVar(TEXT("r.DynamicGlobalIlluminationMethod"), 0.f);
			SetCVar(TEXT("r.ReflectionMethod"), 0.f);
			SetCVar(TEXT("r.Lumen.DiffuseIndirect.Allow"), 0.f);
			SetCVar(TEXT("r.Lumen.Reflections.Allow"), 0.f);
			SetCVar(TEXT("r.VolumetricFog"), 0.f);
			SetCVar(TEXT("r.VolumetricCloud"), 0.f);
			SetCVar(TEXT("r.Shadow.Virtual.Enable"), 0.f);
			SetCVar(TEXT("r.Shadow.CSM.MaxCascades"), 1.f);
			SetCVar(TEXT("r.Shadow.MaxResolution"), 512.f);
			SetCVar(TEXT("r.Shadow.DistanceScale"), 0.35f);
			SetCVar(TEXT("r.AntiAliasingMethod"), 1.f); // FXAA
			SetCVar(TEXT("r.ScreenPercentage"), 50.f);
			SetCVar(TEXT("r.Water.SingleLayer.Reflection"), 0.f);
			SetCVar(TEXT("r.Water.SingleLayer.RefractionDownsampleFactor"), 4.f);
			SetCVar(TEXT("r.SSR.Quality"), 0.f);
			SetCVar(TEXT("foliage.MinimumScreenSize"), 0.005f);
			SetCVar(TEXT("r.DefaultFeature.Bloom"), 0.f);
			SetCVar(TEXT("r.DefaultFeature.AmbientOcclusion"), 0.f);
			SetCVar(TEXT("r.DefaultFeature.MotionBlur"), 0.f);
			break;

		case EPreset::Low:
			SetCVar(TEXT("r.DynamicGlobalIlluminationMethod"), 0.f);
			SetCVar(TEXT("r.ReflectionMethod"), 0.f);
			SetCVar(TEXT("r.Lumen.DiffuseIndirect.Allow"), 0.f);
			SetCVar(TEXT("r.Lumen.Reflections.Allow"), 0.f);
			SetCVar(TEXT("r.VolumetricFog"), 0.f);
			SetCVar(TEXT("r.VolumetricCloud"), 0.f);
			SetCVar(TEXT("r.Shadow.Virtual.Enable"), 0.f);
			SetCVar(TEXT("r.Shadow.CSM.MaxCascades"), 2.f);
			SetCVar(TEXT("r.Shadow.MaxResolution"), 1024.f);
			SetCVar(TEXT("r.Shadow.DistanceScale"), 0.6f);
			SetCVar(TEXT("r.AntiAliasingMethod"), 4.f); // TSR
			SetCVar(TEXT("r.Water.SingleLayer.Reflection"), 0.f);
			SetCVar(TEXT("r.Water.SingleLayer.RefractionDownsampleFactor"), 2.f);
			SetCVar(TEXT("foliage.MinimumScreenSize"), 0.001f);
			break;

		case EPreset::Medium:
			SetCVar(TEXT("r.DynamicGlobalIlluminationMethod"), 1.f);
			SetCVar(TEXT("r.Lumen.ScreenProbeGather.DownsampleFactor"), 4.f);
			SetCVar(TEXT("r.Lumen.Reflections.Allow"), 0.f);
			SetCVar(TEXT("r.ReflectionMethod"), 0.f);
			SetCVar(TEXT("r.VolumetricFog"), 0.f);
			SetCVar(TEXT("r.VolumetricCloud"), 1.f);
			SetCVar(TEXT("r.VolumetricCloud.ViewRaySampleMaxCount"), 8.f);
			SetCVar(TEXT("r.Shadow.Virtual.Enable"), 0.f);
			SetCVar(TEXT("r.Shadow.CSM.MaxCascades"), 3.f);
			SetCVar(TEXT("r.Shadow.MaxResolution"), 1024.f);
			SetCVar(TEXT("r.Shadow.DistanceScale"), 0.7f);
			SetCVar(TEXT("r.AntiAliasingMethod"), 4.f);
			SetCVar(TEXT("r.Water.SingleLayer.Reflection"), 0.f);
			SetCVar(TEXT("r.Water.SingleLayer.RefractionDownsampleFactor"), 2.f);
			SetCVar(TEXT("foliage.MinimumScreenSize"), 0.0008f);
			break;

		case EPreset::High:
			SetCVar(TEXT("r.DynamicGlobalIlluminationMethod"), 1.f);
			SetCVar(TEXT("r.Lumen.ScreenProbeGather.DownsampleFactor"), 2.f);
			SetCVar(TEXT("r.Lumen.Reflections.Allow"), 1.f);
			SetCVar(TEXT("r.Lumen.Reflections.DownsampleFactor"), 2.f);
			SetCVar(TEXT("r.ReflectionMethod"), 1.f);
			SetCVar(TEXT("r.VolumetricFog"), 1.f);
			SetCVar(TEXT("r.VolumetricCloud"), 1.f);
			SetCVar(TEXT("r.VolumetricCloud.ViewRaySampleMaxCount"), 16.f);
			SetCVar(TEXT("r.Shadow.Virtual.Enable"), 0.f);
			SetCVar(TEXT("r.Shadow.CSM.MaxCascades"), 3.f);
			SetCVar(TEXT("r.Shadow.MaxResolution"), 1024.f);
			SetCVar(TEXT("r.Shadow.DistanceScale"), 0.8f);
			SetCVar(TEXT("r.AntiAliasingMethod"), 4.f);
			SetCVar(TEXT("r.Water.SingleLayer.Reflection"), 1.f);
			SetCVar(TEXT("r.Water.SingleLayer.Reflection.DownsampleFactor"), 2.f);
			SetCVar(TEXT("r.Water.SingleLayer.RefractionDownsampleFactor"), 2.f);
			SetCVar(TEXT("foliage.MinimumScreenSize"), 0.0005f);
			break;

		case EPreset::Ultra:
		default:
			SetCVar(TEXT("r.DynamicGlobalIlluminationMethod"), 1.f);
			SetCVar(TEXT("r.Lumen.ScreenProbeGather.DownsampleFactor"), 1.f);
			SetCVar(TEXT("r.Lumen.Reflections.Allow"), 1.f);
			SetCVar(TEXT("r.Lumen.Reflections.DownsampleFactor"), 1.f);
			SetCVar(TEXT("r.ReflectionMethod"), 1.f);
			SetCVar(TEXT("r.VolumetricFog"), 1.f);
			SetCVar(TEXT("r.VolumetricCloud"), 1.f);
			SetCVar(TEXT("r.VolumetricCloud.ViewRaySampleMaxCount"), 32.f);
			SetCVar(TEXT("r.Shadow.Virtual.Enable"), 1.f);
			SetCVar(TEXT("r.Shadow.CSM.MaxCascades"), 4.f);
			SetCVar(TEXT("r.Shadow.MaxResolution"), 2048.f);
			SetCVar(TEXT("r.Shadow.DistanceScale"), 1.f);
			SetCVar(TEXT("r.AntiAliasingMethod"), 4.f);
			SetCVar(TEXT("r.ScreenPercentage"), 100.f);
			SetCVar(TEXT("r.Water.SingleLayer.Reflection"), 1.f);
			SetCVar(TEXT("r.Water.SingleLayer.Reflection.DownsampleFactor"), 1.f);
			SetCVar(TEXT("r.Water.SingleLayer.RefractionDownsampleFactor"), 1.f);
			SetCVar(TEXT("foliage.MinimumScreenSize"), 0.006f);
			break;
		}

		UE_LOG(LogTemp, Display, TEXT("VVPerf: preset -> %s"), GetPresetName(Preset));
	}

	EPreset CyclePreset(int32 Delta)
	{
		const int32 Count = static_cast<int32>(EPreset::Count);
		int32 Index = (static_cast<int32>(GCurrentPreset) + Delta) % Count;
		if (Index < 0)
		{
			Index += Count;
		}
		const EPreset Next = static_cast<EPreset>(Index);
		ApplyPreset(Next);
		return Next;
	}

	bool IsSweepActive()
	{
		return GSweep.bActive;
	}

	void StartSweep(UWorld* World)
	{
		if (!World || GSweep.bActive)
		{
			return;
		}

		GSweep = FSweepState();
		GSweep.bActive = true;
		GSweep.StageIndex = 0;
		GSweep.Elapsed = 0.f;
		GSweep.bMeasuring = false;
		GSweep.Targets = CollectTargets(World);

		GSweep.Report.Reset();
		GSweep.Report.Add(FString::Printf(TEXT("VV perf sweep  %s"), *FDateTime::Now().ToString()));
		GSweep.Report.Add(FString::Printf(TEXT("gpu=%s"), *FPlatformMisc::GetPrimaryGPUBrand()));
		GSweep.Report.Add(FString::Printf(TEXT("preset=%s"), GetPresetName(GCurrentPreset)));
		GSweep.Report.Add(FString::Printf(
			TEXT("targets: foliage=%d water=%d ground=%d road=%d rain=%d skeletal=%d"),
			GSweep.Targets.Foliage.Num(), GSweep.Targets.Water.Num(), GSweep.Targets.Ground.Num(),
			GSweep.Targets.Road.Num(), GSweep.Targets.Rain.Num(), GSweep.Targets.Skeletal.Num()));
		GSweep.Report.Add(TEXT(""));
		WriteReport();

		ApplyStage(World, GSweepStages[0]);
	}

	void TickSweep(UWorld* World, float DeltaSeconds)
	{
		if (!GSweep.bActive || !World)
		{
			return;
		}

		GSweep.Elapsed += DeltaSeconds;
		if (!GSweep.bMeasuring)
		{
			if (GSweep.Elapsed >= GSweepSettleSeconds)
			{
				GSweep.bMeasuring = true;
				GSweep.Elapsed = 0.f;
				GSweep.Samples.Reset();
			}
			return;
		}

		GSweep.Samples.Add(DeltaSeconds);
		if (GSweep.Elapsed < GSweepMeasureSeconds || GSweep.Samples.Num() < GSweepMinSamples)
		{
			return;
		}

		const float MedianMs = Median(GSweep.Samples) * 1000.f;
		const float Fps = MedianMs > 0.f ? 1000.f / MedianMs : 0.f;
		const FSweepStage& Stage = GSweepStages[GSweep.StageIndex];
		GSweep.Report.Add(FString::Printf(TEXT("%-24s %8.1f ms %7.1f fps  n=%d"),
			Stage.Name, MedianMs, Fps, GSweep.Samples.Num()));
		WriteReport();

		++GSweep.StageIndex;
		GSweep.bMeasuring = false;
		GSweep.Elapsed = 0.f;
		GSweep.Samples.Reset();

		if (GSweep.StageIndex >= static_cast<int32>(UE_ARRAY_COUNT(GSweepStages)))
		{
			// Restore the preset the player was using and clean up the sweep.
			ShowEverything(GSweep.Targets);
			ApplyPreset(GCurrentPreset);
			GSweep.Report.Add(TEXT(""));
			GSweep.Report.Add(TEXT("done"));
			WriteReport();
			GSweep.bActive = false;
			return;
		}

		ApplyStage(World, GSweepStages[GSweep.StageIndex]);
	}

	float GetMedianFrameMs()
	{
		if (GSweep.bMeasuring && GSweep.Samples.Num() >= 8)
		{
			TArray<float> Copy = GSweep.Samples;
			return Median(Copy) * 1000.f;
		}
		return static_cast<float>(FApp::GetDeltaTime()) * 1000.f;
	}

	float GetFloraDensityScale()
	{
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("vv.FloraDensity")))
		{
			return CVar->GetFloat();
		}
		return 0.55f;
	}

	float GetFloraDistanceScale()
	{
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("vv.FloraDistance")))
		{
			return CVar->GetFloat();
		}
		return 0.50f;
	}

	int32 GetFloraViewCells()
	{
		return ViewCellsForPreset(GCurrentPreset);
	}
}
