#pragma once

#include "CoreMinimal.h"

class UWorld;

/**
 * Quality presets + a self-measuring benchmark sweep.
 *
 * The game shipped with one hard-coded render profile and still ran at 3 FPS on an
 * RTX 3060, which means the cost is somewhere specific and unknown. Instead of guessing,
 * this module can run a sweep that disables one subsystem at a time and writes the real
 * frame time of each stage to Saved/VVPerf/sweep.txt.
 *
 * Keys while playing: 1..5 = Potato/Low/Medium/High/Ultra, G = run the sweep.
 */
namespace VVPerf
{
	enum class EPreset : uint8
	{
		Potato = 0,
		Low = 1,
		Medium = 2,
		High = 3,
		Ultra = 4,
		Count = 5
	};

	/** Pick a preset from the GPU class; conservative when unknown. */
	EPreset DetectPreset();

	/** Parse -VVQuality=Potato|Low|Medium|High|Ultra from the command line. */
	bool ParsePresetFromCommandLine(EPreset& OutPreset);

	void ApplyPreset(EPreset Preset);
	EPreset GetCurrentPreset();
	EPreset CyclePreset(int32 Delta);

	const TCHAR* GetPresetName(EPreset Preset);
	FString GetPresetLabel(EPreset Preset);

	/**
	 * Vegetation budget of the current preset, for AVVFloraStreaming.
	 *
	 * Exposed as getters rather than read from the CVars directly, because the streaming
	 * actor is spawned right after the preset is applied and must get exactly the values
	 * that preset set, not whatever a stale CVar happens to hold.
	 */
	float GetFloraDensityScale();
	float GetFloraDistanceScale();

	/** View radius in 128 m cells for the current preset. */
	int32 GetFloraViewCells();

	/** Runs the isolation sweep in the background of normal play; writes a report at the end. */
	void StartSweep(UWorld* World);
	bool IsSweepActive();
	void TickSweep(UWorld* World, float DeltaSeconds);

	/** Median frame time of the last N frames, in milliseconds. */
	float GetMedianFrameMs();
}
