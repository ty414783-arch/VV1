#pragma once

#include "CoreMinimal.h"

class UWorld;

/**
 * In-game frame-time verification, driven from the command line.
 *
 * Why this exists in C++ instead of the Python bench used earlier: the Python bridge needs
 * PIE, a live editor, a slate callback and a kept-alive script, and it failed repeatedly for
 * reasons unrelated to the thing being measured (wrong world handle, script exiting, editor
 * quitting). A measurement that is hard to run is a measurement you stop running.
 *
 * Usage:
 *     VV.exe <map> -game -VVMeasure
 *     UnrealEditor.exe <project> <map> -game -VVMeasure
 *
 * It waits for the world to settle, then measures real wall-clock frame time at several
 * camera pitches - because the whole point of this work is that looking at the horizon used
 * to cost four times what looking at the sky cost - writes an ASCII report and quits.
 *
 * Report: Saved/VVDiagnostics/ingame_measure.txt
 */
namespace VVMeasure
{
	/** True if -VVMeasure was passed on the command line. */
	bool IsRequested();

	/**
	 * Start the measurement. Safe to call every frame; only the first call does anything.
	 * Called from AVVGameMode::StartPlay.
	 */
	void MaybeStart(UWorld* World);

	/** Advance the measurement. Called from AVVGameMode::Tick. */
	void Tick(UWorld* World, float DeltaSeconds);

	/** True while a measurement is running, so the HUD can show progress. */
	bool IsRunning();
}
