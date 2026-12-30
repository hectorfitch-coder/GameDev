#include "VDSGameMode.h"

AVDSGameMode::AVDSGameMode()
{
	CurrentPhase = EVDSGamePhase::ScenarioSetup;
}

void AVDSGameMode::SetGamePhase(EVDSGamePhase NewPhase)
{
	if (CurrentPhase == NewPhase)
	{
		return;
	}
	const EVDSGamePhase OldPhase = CurrentPhase;
	CurrentPhase = NewPhase;
	OnGamePhaseChanged.Broadcast(OldPhase, NewPhase);
}

void AVDSGameMode::BeginDriving()
{
	SetGamePhase(EVDSGamePhase::Driving);
}

void AVDSGameMode::EnterSpectatorMode()
{
	SetGamePhase(EVDSGamePhase::PhysicsSimulation);
}

void AVDSGameMode::ShowResultsAndReplay()
{
	SetGamePhase(EVDSGamePhase::ResultsAndReplay);
}

void AVDSGameMode::ResetCurrentScenario()
{
	OnScenarioResetRequested.Broadcast();
	SetGamePhase(EVDSGamePhase::ScenarioSetup);
}
