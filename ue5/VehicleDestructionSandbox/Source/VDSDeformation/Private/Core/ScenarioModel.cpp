#include "Core/ScenarioModel.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <sstream>

namespace VDS
{
	namespace
	{
		const char* const kLayoutNames[] = { "Straightaway", "CurvedInterchange", "TunnelExit", "TollPlazaMerge" };
		const char* const kWeatherNames[] = { "Clear", "Overcast", "Rain", "Fog" };
		const char* const kPropNames[] = { "ConcreteBarrier", "WaterBarrel", "OverheadGantry", "TrafficCone" };

		std::string EscapeJson(const std::string& Input)
		{
			std::string Out;
			Out.reserve(Input.size() + 8);
			for (char C : Input)
			{
				if (C == '"' || C == '\\') { Out.push_back('\\'); Out.push_back(C); }
				else if (C == '\n') Out += "\\n";
				else if (C == '\r') Out += "\\r";
				else if (C == '\t') Out += "\\t";
				else Out.push_back(C);
			}
			return Out;
		}

		// Minimal self-contained JSON parser tailored for ScenarioData round-trip serialisation.
		struct JsonParser
		{
			const std::string& Src;
			size_t Pos = 0;

			void SkipWs()
			{
				while (Pos < Src.size() && std::isspace(static_cast<unsigned char>(Src[Pos]))) ++Pos;
			}

			bool Consume(char Expected)
			{
				SkipWs();
				if (Pos < Src.size() && Src[Pos] == Expected) { ++Pos; return true; }
				return false;
			}

			bool ParseString(std::string& Out)
			{
				SkipWs();
				if (Pos >= Src.size() || Src[Pos] != '"') return false;
				++Pos;
				Out.clear();
				while (Pos < Src.size())
				{
					char C = Src[Pos++];
					if (C == '"') return true;
					if (C == '\\' && Pos < Src.size())
					{
						char Esc = Src[Pos++];
						if (Esc == 'n') Out.push_back('\n');
						else if (Esc == 'r') Out.push_back('\r');
						else if (Esc == 't') Out.push_back('\t');
						else Out.push_back(Esc);
					}
					else Out.push_back(C);
				}
				return false;
			}

			bool ParseNumber(double& Out)
			{
				SkipWs();
				const char* Start = Src.c_str() + Pos;
				char* End = nullptr;
				Out = std::strtod(Start, &End);
				if (End == Start) return false;
				Pos = static_cast<size_t>(End - Src.c_str());
				return true;
			}

			bool ParseBool(bool& Out)
			{
				SkipWs();
				if (Src.compare(Pos, 4, "true") == 0) { Pos += 4; Out = true; return true; }
				if (Src.compare(Pos, 5, "false") == 0) { Pos += 5; Out = false; return true; }
				return false;
			}

			bool ParseVec3(Vec3& Out)
			{
				if (!Consume('[')) return false;
				double X = 0, Y = 0, Z = 0;
				if (!ParseNumber(X) || !Consume(',') || !ParseNumber(Y) || !Consume(',') || !ParseNumber(Z) || !Consume(']'))
					return false;
				Out = { static_cast<float>(X), static_cast<float>(Y), static_cast<float>(Z) };
				return true;
			}

			bool SkipValue()
			{
				SkipWs();
				if (Pos >= Src.size()) return false;
				const char C = Src[Pos];
				if (C == '"') { std::string Tmp; return ParseString(Tmp); }
				if (C == '{')
				{
					++Pos;
					if (Consume('}')) return true;
					while (true)
					{
						std::string K;
						if (!ParseString(K) || !Consume(':') || !SkipValue()) return false;
						if (Consume('}')) return true;
						if (!Consume(',')) return false;
					}
				}
				if (C == '[')
				{
					++Pos;
					if (Consume(']')) return true;
					while (true)
					{
						if (!SkipValue()) return false;
						if (Consume(']')) return true;
						if (!Consume(',')) return false;
					}
				}
				if (C == 't' || C == 'f') { bool B; return ParseBool(B); }
				if (Src.compare(Pos, 4, "null") == 0) { Pos += 4; return true; }
				double Num;
				return ParseNumber(Num);
			}
		};

		template <typename TEnum>
		TEnum ParseEnum(const std::string& Name, const char* const* Names, size_t Count, TEnum Fallback)
		{
			for (size_t i = 0; i < Count; ++i)
			{
				if (Name == Names[i]) return static_cast<TEnum>(i);
			}
			return Fallback;
		}
	}

	const char* HighwayLayoutName(HighwayLayout Layout)
	{
		const size_t Idx = static_cast<size_t>(Layout);
		return (Idx < 4) ? kLayoutNames[Idx] : "Straightaway";
	}

	const char* WeatherConditionName(WeatherCondition Weather)
	{
		const size_t Idx = static_cast<size_t>(Weather);
		return (Idx < 4) ? kWeatherNames[Idx] : "Clear";
	}

	const char* PropTypeName(PropType Type)
	{
		const size_t Idx = static_cast<size_t>(Type);
		return (Idx < 4) ? kPropNames[Idx] : "ConcreteBarrier";
	}

	std::string SerializeScenarioToJson(const ScenarioData& S)
	{
		std::ostringstream Os;
		Os << std::fixed << std::setprecision(3);
		Os << "{\n";
		Os << "  \"schemaVersion\": 1,\n";
		Os << "  \"name\": \"" << EscapeJson(S.Name) << "\",\n";
		Os << "  \"layout\": \"" << HighwayLayoutName(S.Layout) << "\",\n";
		Os << "  \"environment\": {\n";
		Os << "    \"weather\": \"" << WeatherConditionName(S.Environment.Weather) << "\",\n";
		Os << "    \"timeOfDayHours\": " << S.Environment.TimeOfDayHours << ",\n";
		Os << "    \"roadFriction\": " << S.Environment.RoadFriction << ",\n";
		Os << "    \"fogDensity\": " << S.Environment.FogDensity << "\n";
		Os << "  },\n";

		Os << "  \"vehicles\": [\n";
		for (size_t i = 0; i < S.Vehicles.size(); ++i)
		{
			const PlacedVehicle& V = S.Vehicles[i];
			Os << "    {"
			   << "\"id\": " << V.Id
			   << ", \"category\": \"" << VehicleCategoryName(V.Category) << "\""
			   << ", \"pos\": [" << V.PositionMeters.x << ", " << V.PositionMeters.y << ", " << V.PositionMeters.z << "]"
			   << ", \"yawDeg\": " << V.YawDegrees
			   << ", \"speedMps\": " << V.InitialSpeedMps
			   << ", \"player\": " << (V.bPlayerControlled ? "true" : "false")
			   << ", \"ai\": " << (V.bAIControlled ? "true" : "false")
			   << "}" << (i + 1 < S.Vehicles.size() ? "," : "") << "\n";
		}
		Os << "  ],\n";

		Os << "  \"props\": [\n";
		for (size_t i = 0; i < S.Props.size(); ++i)
		{
			const PlacedProp& P = S.Props[i];
			Os << "    {"
			   << "\"id\": " << P.Id
			   << ", \"type\": \"" << PropTypeName(P.Type) << "\""
			   << ", \"pos\": [" << P.PositionMeters.x << ", " << P.PositionMeters.y << ", " << P.PositionMeters.z << "]"
			   << ", \"yawDeg\": " << P.YawDegrees
			   << ", \"scale\": [" << P.Scale.x << ", " << P.Scale.y << ", " << P.Scale.z << "]"
			   << "}" << (i + 1 < S.Props.size() ? "," : "") << "\n";
		}
		Os << "  ]\n";
		Os << "}\n";
		return Os.str();
	}

	bool DeserializeScenarioFromJson(const std::string& Json, ScenarioData& OutScenario, std::string* OutError)
	{
		JsonParser P{ Json, 0 };
		ScenarioData Result;
		auto Fail = [&](const char* Msg)
		{
			if (OutError) *OutError = Msg;
			return false;
		};

		if (!P.Consume('{')) return Fail("Expected root '{'");
		if (!P.Consume('}'))
		{
			while (true)
			{
				std::string Key;
				if (!P.ParseString(Key) || !P.Consume(':')) return Fail("Invalid root key");
				if (Key == "name")
				{
					if (!P.ParseString(Result.Name)) return Fail("Invalid name string");
				}
				else if (Key == "layout")
				{
					std::string Val;
					if (!P.ParseString(Val)) return Fail("Invalid layout string");
					Result.Layout = ParseEnum(Val, kLayoutNames, 4, HighwayLayout::Straightaway);
				}
				else if (Key == "environment")
				{
					if (!P.Consume('{')) return Fail("Expected environment '{'");
					if (!P.Consume('}'))
					{
						while (true)
						{
							std::string EKey;
							if (!P.ParseString(EKey) || !P.Consume(':')) return Fail("Invalid environment key");
							if (EKey == "weather")
							{
								std::string W;
								if (!P.ParseString(W)) return Fail("Invalid weather string");
								Result.Environment.Weather = ParseEnum(W, kWeatherNames, 4, WeatherCondition::Clear);
							}
							else if (EKey == "timeOfDayHours")
							{
								double N = 0; if (!P.ParseNumber(N)) return Fail("Invalid timeOfDayHours");
								Result.Environment.TimeOfDayHours = static_cast<float>(N);
							}
							else if (EKey == "roadFriction")
							{
								double N = 0; if (!P.ParseNumber(N)) return Fail("Invalid roadFriction");
								Result.Environment.RoadFriction = static_cast<float>(N);
							}
							else if (EKey == "fogDensity")
							{
								double N = 0; if (!P.ParseNumber(N)) return Fail("Invalid fogDensity");
								Result.Environment.FogDensity = static_cast<float>(N);
							}
							else
							{
								if (!P.SkipValue()) return Fail("Failed skipping unknown env field");
							}
							if (P.Consume('}')) break;
							if (!P.Consume(',')) return Fail("Expected ',' or '}' in environment");
						}
					}
				}
				else if (Key == "vehicles")
				{
					if (!P.Consume('[')) return Fail("Expected vehicles '['");
					if (!P.Consume(']'))
					{
						while (true)
						{
							if (!P.Consume('{')) return Fail("Expected vehicle '{'");
							PlacedVehicle V;
							if (!P.Consume('}'))
							{
								while (true)
								{
									std::string VKey;
									if (!P.ParseString(VKey) || !P.Consume(':')) return Fail("Invalid vehicle key");
									if (VKey == "id") { double N; if (!P.ParseNumber(N)) return Fail("Invalid vehicle id"); V.Id = static_cast<uint32_t>(N); }
									else if (VKey == "category") { std::string C; if (!P.ParseString(C)) return Fail("Invalid category"); V.Category = ParseVehicleCategory(C.c_str()); }
									else if (VKey == "pos") { if (!P.ParseVec3(V.PositionMeters)) return Fail("Invalid vehicle pos"); }
									else if (VKey == "yawDeg") { double N; if (!P.ParseNumber(N)) return Fail("Invalid yawDeg"); V.YawDegrees = static_cast<float>(N); }
									else if (VKey == "speedMps") { double N; if (!P.ParseNumber(N)) return Fail("Invalid speedMps"); V.InitialSpeedMps = static_cast<float>(N); }
									else if (VKey == "player") { if (!P.ParseBool(V.bPlayerControlled)) return Fail("Invalid player flag"); }
									else if (VKey == "ai") { if (!P.ParseBool(V.bAIControlled)) return Fail("Invalid ai flag"); }
									else { if (!P.SkipValue()) return Fail("Failed skipping unknown vehicle field"); }
									if (P.Consume('}')) break;
									if (!P.Consume(',')) return Fail("Expected ',' or '}' in vehicle");
								}
							}
							Result.Vehicles.push_back(V);
							if (P.Consume(']')) break;
							if (!P.Consume(',')) return Fail("Expected ',' or ']' in vehicles");
						}
					}
				}
				else if (Key == "props")
				{
					if (!P.Consume('[')) return Fail("Expected props '['");
					if (!P.Consume(']'))
					{
						while (true)
						{
							if (!P.Consume('{')) return Fail("Expected prop '{'");
							PlacedProp Pr;
							if (!P.Consume('}'))
							{
								while (true)
								{
									std::string PKey;
									if (!P.ParseString(PKey) || !P.Consume(':')) return Fail("Invalid prop key");
									if (PKey == "id") { double N; if (!P.ParseNumber(N)) return Fail("Invalid prop id"); Pr.Id = static_cast<uint32_t>(N); }
									else if (PKey == "type") { std::string T; if (!P.ParseString(T)) return Fail("Invalid prop type"); Pr.Type = ParseEnum(T, kPropNames, 4, PropType::ConcreteBarrier); }
									else if (PKey == "pos") { if (!P.ParseVec3(Pr.PositionMeters)) return Fail("Invalid prop pos"); }
									else if (PKey == "yawDeg") { double N; if (!P.ParseNumber(N)) return Fail("Invalid prop yawDeg"); Pr.YawDegrees = static_cast<float>(N); }
									else if (PKey == "scale") { if (!P.ParseVec3(Pr.Scale)) return Fail("Invalid prop scale"); }
									else { if (!P.SkipValue()) return Fail("Failed skipping unknown prop field"); }
									if (P.Consume('}')) break;
									if (!P.Consume(',')) return Fail("Expected ',' or '}' in prop");
								}
							}
							Result.Props.push_back(Pr);
							if (P.Consume(']')) break;
							if (!P.Consume(',')) return Fail("Expected ',' or ']' in props");
						}
					}
				}
				else
				{
					if (!P.SkipValue()) return Fail("Failed skipping unknown root field");
				}
				if (P.Consume('}')) break;
				if (!P.Consume(',')) return Fail("Expected ',' or '}' at root");
			}
		}

		OutScenario = std::move(Result);
		return true;
	}

	ScenarioData CreateDefaultHighwayScenario(uint32_t VehicleCount)
	{
		ScenarioData Data;
		Data.Name = "Fictional Highway Testbed (" + std::to_string(VehicleCount) + " Vehicles)";
		Data.Layout = HighwayLayout::Straightaway;
		Data.Environment.Weather = WeatherCondition::Clear;
		Data.Environment.TimeOfDayHours = 15.0f;
		Data.Environment.RoadFriction = 0.92f;
		Data.Environment.FogDensity = 0.015f;

		const float LaneX[4] = { -5.4f, -1.8f, 1.8f, 5.4f };
		const VehicleCategory Cycle[8] = {
			VehicleCategory::Car, VehicleCategory::SUV, VehicleCategory::Car, VehicleCategory::Van,
			VehicleCategory::Car, VehicleCategory::Bus, VehicleCategory::SUV, VehicleCategory::Lorry
		};

		// Player vehicle starts behind the first cluster at high speed to trigger a realistic pile-up.
		if (VehicleCount > 0)
		{
			PlacedVehicle Player;
			Player.Id = 1;
			Player.Category = VehicleCategory::SUV;
			Player.PositionMeters = { LaneX[1], 0.0f, 0.0f };
			Player.YawDegrees = 0.0f;
			Player.InitialSpeedMps = 36.0f; // ~130 km/h closing run
			Player.bPlayerControlled = true;
			Player.bAIControlled = false;
			Data.Vehicles.push_back(Player);
		}

		for (uint32_t i = 1; i < VehicleCount; ++i)
		{
			const uint32_t Lane = i % 4;
			const uint32_t Row = (i - 1) / 4;
			PlacedVehicle V;
			V.Id = i + 1;
			V.Category = Cycle[i % 8];
			// Pack initial rows tightly enough so chain-reaction cascades develop naturally.
			const float SpacingZ = 10.5f + static_cast<float>(Row) * 11.2f;
			V.PositionMeters = { LaneX[Lane], 0.0f, 18.0f + SpacingZ };
			V.YawDegrees = 0.0f;
			// Front traffic slowed down (e.g. fictional closed-course congestion test).
			V.InitialSpeedMps = (Row < 3) ? 8.0f : 14.0f + static_cast<float>(Lane) * 1.2f;
			V.bPlayerControlled = false;
			V.bAIControlled = true;
			Data.Vehicles.push_back(V);
		}

		// Fictional roadside concrete Jersey barriers along both shoulders.
		for (uint32_t i = 0; i < 12; ++i)
		{
			PlacedProp LeftBarrier;
			LeftBarrier.Id = 1000 + i * 2;
			LeftBarrier.Type = PropType::ConcreteBarrier;
			LeftBarrier.PositionMeters = { -8.6f, 0.0f, 10.0f + static_cast<float>(i) * 18.0f };
			Data.Props.push_back(LeftBarrier);

			PlacedProp RightBarrier;
			RightBarrier.Id = 1001 + i * 2;
			RightBarrier.Type = PropType::ConcreteBarrier;
			RightBarrier.PositionMeters = { 8.6f, 0.0f, 10.0f + static_cast<float>(i) * 18.0f };
			Data.Props.push_back(RightBarrier);
		}

		return Data;
	}

	void ScenarioState::SetScenario(const ScenarioData& Data)
	{
		Current = Data;
	}

	void ScenarioState::CaptureResetSnapshot()
	{
		Snapshot = Current;
		bHasSnapshot = true;
	}

	void ScenarioState::RestoreResetSnapshot()
	{
		if (bHasSnapshot)
		{
			Current = Snapshot;
		}
	}

	void ScenarioState::AddVehicle(const PlacedVehicle& Vehicle)
	{
		Current.Vehicles.push_back(Vehicle);
	}

	bool ScenarioState::RepositionVehicle(uint32_t Id, const Vec3& NewPos, float NewYawDegrees)
	{
		for (PlacedVehicle& V : Current.Vehicles)
		{
			if (V.Id == Id)
			{
				V.PositionMeters = NewPos;
				V.YawDegrees = NewYawDegrees;
				return true;
			}
		}
		return false;
	}

	bool ScenarioState::RemoveVehicle(uint32_t Id)
	{
		auto It = std::remove_if(Current.Vehicles.begin(), Current.Vehicles.end(),
			[Id](const PlacedVehicle& V) { return V.Id == Id; });
		if (It == Current.Vehicles.end()) return false;
		Current.Vehicles.erase(It, Current.Vehicles.end());
		return true;
	}

	void ScenarioState::AddProp(const PlacedProp& Prop)
	{
		Current.Props.push_back(Prop);
	}
}
