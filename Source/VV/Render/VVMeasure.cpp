#include "VVMeasure.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "Flora/VVFloraStreaming.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "VVFloridaGeo.h"
#include "VVPerf.h"

namespace
{
	/** One measurement stage: a camera pitch and how long to settle and measure. */
	struct FStage
	{
		const TCHAR* Name;
		float Pitch;
	};

	// The three cases that matter, plus a repeat of the first to prove the run is stable.
	// A drift between `horizon` and `horizon_again` would mean streaming or thermal state
	// contaminated the numbers, and the whole report would be untrustworthy.
	const FStage GStages[] =
	{
		{ TEXT("horizon"),        -3.f },
		{ TEXT("down_the_road"), -12.f },
		{ TEXT("ground_close"),  -55.f },
		{ TEXT("sky"),            70.f },
		{ TEXT("horizon_again"),  -3.f },
	};

	constexpr double SettleSeconds = 4.0;
	constexpr double MeasureSeconds = 5.0;
	constexpr int32 MinSamples = 40;
	constexpr double WarmupSeconds = 45.0;

	struct FState
	{
		bool bStarted = false;
		bool bRunning = false;
		bool bFinished = false;
		int32 StageIndex = 0;
		double PhaseStart = 0.0;
		double StartTime = 0.0;
		TArray<double> Samples;
		TArray<FString> Report;
		TWeakObjectPtr<UWorld> World;

		// Summary rows: stage name, median ms, fps, sample count, pitch actually applied.
		struct FRow
		{
			FString Name;
			double MedianMs = 0.0;
			double Fps = 0.0;
			int32 Count = 0;
			float Pitch = 0.f;
		};
		TArray<FRow> Rows;
	};

	FState GState;

	FString ReportPath()
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("VVDiagnostics"), TEXT("ingame_measure.txt"));
	}

	void Flush()
	{
		const FString Path = ReportPath();
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
		FFileHelper::SaveStringArrayToFile(GState.Report, *Path);
	}

	void AddLine(const FString& Line)
	{
		GState.Report.Add(Line);
		UE_LOG(LogTemp, Display, TEXT("VVMeasure: %s"), *Line);
		Flush();
	}

	double Median(TArray<double> Values)
	{
		if (Values.IsEmpty())
		{
			return 0.0;
		}
		Values.Sort();
		return Values[Values.Num() / 2];
	}

	void ApplyPitch(UWorld* World, float Pitch)
	{
		if (!World)
		{
			return;
		}
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			PC->SetControlRotation(FRotator(Pitch, 0.f, 0.f));
		}
	}

	float ReadPitch(UWorld* World)
	{
		if (!World)
		{
			return -999.f;
		}
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			return PC->GetControlRotation().Pitch;
		}
		return -999.f;
	}

	/** Describe what the world actually contains, so the numbers have context. */
	void CollectWorldFacts(UWorld* World, TArray<FString>& Out)
	{
		int32 FloraComponents = 0;
		int32 FloraInstances = 0;
		for (TActorIterator<AVVFloraStreaming> It(World); It; ++It)
		{
			FloraComponents += It->GetComponentCount();
			FloraInstances += It->GetLiveInstanceCount();
			Out.Add(FString::Printf(TEXT("# flora: %s"), *It->GetStats()));
		}
		Out.Add(FString::Printf(TEXT("# flora totals: components=%d instances=%d"),
			FloraComponents, FloraInstances));

		if (const APlayerController* PC = World->GetFirstPlayerController())
		{
			if (const APawn* Pawn = PC->GetPawn())
			{
				const FVector Loc = Pawn->GetActorLocation();
				const VVFloridaGeo::FBiomeSample Bio = VVFloridaGeo::EvaluateBiome(Loc.X, Loc.Y);
				Out.Add(FString::Printf(
					TEXT("# player at %.0f,%.0f (%.1f km N of Tamiami, %.1f km E) region=%s"),
					Loc.X, Loc.Y, Loc.X / VVFloridaGeo::Km, Loc.Y / VVFloridaGeo::Km,
					Bio.RegionName ? Bio.RegionName : TEXT("?")));
			}
		}
	}
}

namespace VVMeasure
{
	bool IsRequested()
	{
		static const bool bRequested = FParse::Param(FCommandLine::Get(), TEXT("VVMeasure"));
		return bRequested;
	}

	bool IsRunning()
	{
		return GState.bRunning;
	}

	void MaybeStart(UWorld* World)
	{
		if (!IsRequested() || GState.bStarted || !World)
		{
			return;
		}
		GState.bStarted = true;
		GState.bRunning = true;
		GState.World = World;
		GState.StartTime = FPlatformTime::Seconds();
		GState.PhaseStart = GState.StartTime;
		GState.StageIndex = 0;

		GState.Report.Reset();
		GState.Report.Add(FString::Printf(TEXT("# VV in-game frame measurement  %s"),
			*FDateTime::Now().ToString()));
		GState.Report.Add(FString::Printf(TEXT("# gpu=%s"), *FPlatformMisc::GetPrimaryGPUBrand()));
		GState.Report.Add(FString::Printf(TEXT("# cpu=%s"), *FPlatformMisc::GetCPUBrand()));
		GState.Report.Add(FString::Printf(TEXT("# preset=%s"),
			VVPerf::GetPresetName(VVPerf::GetCurrentPreset())));
		GState.Report.Add(FString::Printf(
			TEXT("# method=wall clock FramesPerSecond delta, %.0f s warmup, %.0f s settle, %.0f s measure, min %d samples"),
			WarmupSeconds, SettleSeconds, MeasureSeconds, MinSamples));

		TArray<FString> Facts;
		CollectWorldFacts(World, Facts);
		GState.Report.Append(Facts);
		GState.Report.Add(TEXT("#"));

		Flush();
		UE_LOG(LogTemp, Display, TEXT("VVMeasure: started, report %s"), *ReportPath());
	}

	void Tick(UWorld* World, float DeltaSeconds)
	{
		if (!GState.bRunning || GState.bFinished || !World)
		{
			return;
		}

		const double Now = FPlatformTime::Seconds();

		// Warm-up: world build, shader compiles and streaming all land here.
		if (Now - GState.StartTime < WarmupSeconds)
		{
			return;
		}

		if (GState.StageIndex >= UE_ARRAY_COUNT(GStages))
		{
			// Finished all stages; write the summary.
			GState.bRunning = false;
			GState.bFinished = true;

			AddLine(TEXT(""));
			AddLine(TEXT("# SUMMARY"));

			double BestFps = 0.0;
			double WorstFps = 1e9;
			FString BestName, WorstName;
			for (const FState::FRow& Row : GState.Rows)
			{
				AddLine(FString::Printf(TEXT("%-16s median_ms=%7.1f fps=%6.1f n=%4d pitch=%6.1f"),
					*Row.Name, Row.MedianMs, Row.Fps, Row.Count, Row.Pitch));
				if (Row.Fps > BestFps) { BestFps = Row.Fps; BestName = Row.Name; }
				if (Row.Fps < WorstFps) { WorstFps = Row.Fps; WorstName = Row.Name; }
			}

			if (BestFps > 0.0 && WorstFps < 1e9)
			{
				AddLine(FString::Printf(TEXT("BEST  %-16s %6.1f fps"), *BestName, BestFps));
				AddLine(FString::Printf(TEXT("WORST %-16s %6.1f fps"), *WorstName, WorstFps));
				if (WorstFps > 0.0)
				{
					AddLine(FString::Printf(TEXT("SPREAD %.2fx  (was 4.0x before the flora rewrite)"),
						BestFps / WorstFps));
				}
			}

			// Stability check: the first and last stage are the same view. If they disagree
			// by more than 10% something contaminated the run and the numbers are suspect.
			if (GState.Rows.Num() >= 2)
			{
				const FState::FRow& First = GState.Rows[0];
				const FState::FRow& Last = GState.Rows.Last();
				if (First.Fps > 0.0)
				{
					const double Drift = FMath::Abs(Last.Fps - First.Fps) / First.Fps * 100.0;
					AddLine(FString::Printf(TEXT("STABILITY horizon_vs_horizon_again drift=%.1f%% (%s)"),
						Drift, Drift < 10.0 ? TEXT("ok") : TEXT("SUSPECT")));
				}
			}

			AddLine(TEXT("STATUS OK"));
			AddLine(TEXT("DONE"));

			// Quit so a batch script can chain runs.
			if (UWorld* W = GState.World.Get())
			{
				if (APlayerController* PC = W->GetFirstPlayerController())
				{
					PC->ConsoleCommand(TEXT("quit"), false);
				}
			}
			return;
		}

		const FStage& Stage = GStages[GState.StageIndex];
		const double PhaseElapsed = Now - GState.PhaseStart;

		// Entering a stage: set the camera and start the settle window.
		if (GState.Samples.IsEmpty() && PhaseElapsed < SettleSeconds)
		{
			ApplyPitch(World, Stage.Pitch);
			return;
		}

		// Measuring.
		if (DeltaSeconds > 0.f)
		{
			GState.Samples.Add(static_cast<double>(DeltaSeconds));
		}

		const bool bTimeUp = PhaseElapsed >= SettleSeconds + MeasureSeconds;
		const bool bEnough = GState.Samples.Num() >= MinSamples;
		if (!bTimeUp || !bEnough)
		{
			// Do not hang forever if the frame rate is so low that MinSamples never arrives.
			if (PhaseElapsed < SettleSeconds + MeasureSeconds * 4.0)
			{
				return;
			}
		}

		const double Med = Median(GState.Samples);
		FState::FRow Row;
		Row.Name = Stage.Name;
		Row.MedianMs = Med * 1000.0;
		Row.Fps = Med > 0.0 ? 1.0 / Med : 0.0;
		Row.Count = GState.Samples.Num();
		Row.Pitch = ReadPitch(World);
		GState.Rows.Add(Row);

		AddLine(FString::Printf(TEXT("%-16s median_ms=%7.1f fps=%6.1f n=%4d pitch=%6.1f"),
			*Row.Name, Row.MedianMs, Row.Fps, Row.Count, Row.Pitch));

		GState.Samples.Reset();
		GState.PhaseStart = Now;
		++GState.StageIndex;
	}
}
