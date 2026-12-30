#include "VDSScenarioSubsystem.h"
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
