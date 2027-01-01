#include "VDSScenarioSubsystem.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

FString UVDSScenarioSubsystem::ResolveScenarioPath(const FString& SlotName)
{
	const FString SafeName = FPaths::MakeValidFileName(SlotName.IsEmpty() ? TEXT("default") : SlotName);
	return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Scenarios"), SafeName + TEXT(".json"));
}

void UVDSScenarioSubsystem::LoadDefaultHighwayScenario(int32 VehicleCount)
{
	const uint32_t Clamped = static_cast<uint32_t>(FMath::Clamp(VehicleCount, 1, 200));
	State.SetScenario(VDS::CreateDefaultHighwayScenario(Clamped));
	State.CaptureResetSnapshot();
}

bool UVDSScenarioSubsystem::SaveScenarioToFile(const FString& SlotName)
{
	const std::string Json = VDS::SerializeScenarioToJson(State.GetScenario());
	return FFileHelper::SaveStringToFile(UTF8_TO_TCHAR(Json.c_str()), *ResolveScenarioPath(SlotName));
}

bool UVDSScenarioSubsystem::LoadScenarioFromFile(const FString& SlotName)
{
	FString FileText;
	if (!FFileHelper::LoadFileToString(FileText, *ResolveScenarioPath(SlotName)))
	{
		return false;
	}
	VDS::ScenarioData Parsed;
	if (!VDS::DeserializeScenarioFromJson(TCHAR_TO_UTF8(*FileText), Parsed))
	{
		return false;
	}
	State.SetScenario(Parsed);
	State.CaptureResetSnapshot();
	return true;
}

bool UVDSScenarioSubsystem::SaveSceneToFile(const FString& SlotName, const VDS::SavedScene& Scene, FString& OutError)
{
	// Nothing is written that could not be loaded again.
	const std::string Why = VDS::CheckScene(Scene);
	if (!Why.empty())
	{
		OutError = FString::Printf(TEXT("Scene not saved: %s"), UTF8_TO_TCHAR(Why.c_str()));
		return false;
	}
	VDS::ScenarioData Data;
	Data.Name = "Saved scene";
	Data.Environment.Weather = static_cast<VDS::WeatherCondition>(Scene.Weather);
	Data.bHasScene = true;
	Data.Scene = Scene;
	const FString Text = UTF8_TO_TCHAR(VDS::SerializeScenarioToJson(Data).c_str());

	// Written beside the old file and moved over it, so that a failed write leaves the old one whole.
	const FString Path = ResolveScenarioPath(SlotName);
	const FString Temp = Path + TEXT(".tmp");
	// A copy left by a failed move may be the only one, so it is put in place before being written over.
	if (!FPaths::FileExists(Path) && FPaths::FileExists(Temp) && !IFileManager::Get().Move(*Path, *Temp))
	{
		OutError = TEXT("Could not save the scene");
		return false;
	}
	FString Written;
	if (!FFileHelper::SaveStringToFile(Text, *Temp) || !FFileHelper::LoadFileToString(Written, *Temp) || Written != Text)
	{
		IFileManager::Get().Delete(*Temp);
		OutError = TEXT("Could not save the scene");
		return false;
	}
	// Moving may delete the old file first, so if it fails the new one is kept: it can still be loaded.
	if (!IFileManager::Get().Move(*Path, *Temp, true))
	{
		OutError = TEXT("Could not save the scene");
		return false;
	}
	return true;
}

bool UVDSScenarioSubsystem::ReadSceneFile(const FString& SlotName, VDS::ScenarioData& OutData, FString& OutError) const
{
	FString Path = ResolveScenarioPath(SlotName);
	// Left behind if a save could not be moved into place.
	if (!FPaths::FileExists(Path)) Path += TEXT(".tmp");
	if (!FPaths::FileExists(Path))
	{
		OutError = TEXT("No saved scene");
		return false;
	}
	if (IFileManager::Get().FileSize(*Path) > VDS::MaxScenarioFileBytes)
	{
		OutError = TEXT("Saved scene not loaded: file too large");
		return false;
	}
	FString FileText;
	std::string Why;
	if (!FFileHelper::LoadFileToString(FileText, *Path) || !VDS::DeserializeScenarioFromJson(TCHAR_TO_UTF8(*FileText), OutData, &Why)
		|| (OutData.bHasScene && !(Why = VDS::CheckScene(OutData.Scene)).empty()))
	{
		OutError = FString::Printf(TEXT("Saved scene not loaded: %s"), Why.empty() ? TEXT("unreadable file") : UTF8_TO_TCHAR(Why.c_str()));
		return false;
	}
	return true;
}

void UVDSScenarioSubsystem::CaptureResetSnapshot()
{
	State.CaptureResetSnapshot();
}

void UVDSScenarioSubsystem::ResetScenario()
{
	State.RestoreResetSnapshot();
}

void UVDSScenarioSubsystem::SetEnvironment(EVDSWeatherCondition Weather, float TimeOfDayHours, float RoadFriction)
{
	VDS::EnvironmentalConditions& Env = State.GetMutableScenario().Environment;
	Env.Weather = static_cast<VDS::WeatherCondition>(static_cast<uint8>(Weather));
	Env.TimeOfDayHours = FMath::Clamp(TimeOfDayHours, 0.0f, 24.0f);
	Env.RoadFriction = FMath::Clamp(RoadFriction, 0.1f, 1.2f);
}

FString UVDSScenarioSubsystem::ExportCurrentScenarioJson() const
{
	return UTF8_TO_TCHAR(VDS::SerializeScenarioToJson(State.GetScenario()).c_str());
}
