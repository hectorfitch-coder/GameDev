#include "Core/MenuFlow.h"
#include <algorithm>
#include <cmath>

namespace VDS
{
	namespace
	{
		bool IsJobMode(ChallengeMode Mode)
		{
			return Mode == ChallengeMode::PileUp || Mode == ChallengeMode::RushHour || Mode == ChallengeMode::SetPiece;
		}
	}

	void MenuFlow::Show(MenuScreen Next)
	{
		Screen = Next;
		// Pause is over the drive, whichever way it is come to, and so are Options opened from it.
		const bool bOverDrive = Next == MenuScreen::Drive || Next == MenuScreen::Pause || (Next == MenuScreen::Options && From(Next) == MenuScreen::Pause);
		Music = bOverDrive ? MusicState::Driving
			: Next == MenuScreen::Results ? MusicState::Results : MusicState::Menu;
	}

	void MenuFlow::Open(MenuScreen Next)
	{
		From(Next) = Screen;
		Show(Next);
	}

	bool MenuFlow::Begin()
	{
		if (Screen != MenuScreen::FirstStart) return false;
		Mode = ChallengeMode::PileUp;
		Open(MenuScreen::Drive);
		return true;
	}

	bool MenuFlow::OpenJobs()
	{
		if (Screen != MenuScreen::Title && Screen != MenuScreen::Results) return false;
		Show(MenuScreen::Jobs);
		return true;
	}

	bool MenuFlow::ChooseJob(ChallengeMode Job)
	{
		if (Screen != MenuScreen::Jobs || !IsJobMode(Job)) return false;
		Mode = Job;
		Open(MenuScreen::Setup);
		return true;
	}

	bool MenuFlow::QuickDrive(ChallengeMode Job)
	{
		if (Screen != MenuScreen::Jobs || !IsJobMode(Job)) return false;
		Mode = Job;
		Open(Job == ChallengeMode::SetPiece ? MenuScreen::Build : MenuScreen::Drive);
		return true;
	}

	bool MenuFlow::OpenFreeDrive()
	{
		if (Screen != MenuScreen::Title) return false;
		Mode = ChallengeMode::FreePlay;
		Open(MenuScreen::Setup);
		return true;
	}

	bool MenuFlow::OpenEnterCode()
	{
		if (Screen != MenuScreen::Title) return false;
		Open(MenuScreen::EnterCode);
		return true;
	}

	bool MenuFlow::AcceptCode(ChallengeMode Job)
	{
		if (Screen != MenuScreen::EnterCode || !IsJobMode(Job)) return false;
		Mode = Job;
		Open(MenuScreen::Setup);
		return true;
	}

	bool MenuFlow::OpenOptions()
	{
		if (Screen != MenuScreen::Title && Screen != MenuScreen::Pause) return false;
		Open(MenuScreen::Options);
		return true;
	}

	bool MenuFlow::OpenBuild()
	{
		if (Screen != MenuScreen::Setup) return false;
		Open(MenuScreen::Build);
		return true;
	}

	bool MenuFlow::StartDrive()
	{
		const bool bFromSetup = Screen == MenuScreen::Setup && Mode != ChallengeMode::SetPiece;
		if (!bFromSetup && Screen != MenuScreen::Build) return false;
		Open(MenuScreen::Drive);
		return true;
	}

	bool MenuFlow::FinishRun()
	{
		if (Screen != MenuScreen::Drive) return false;
		Open(MenuScreen::Results);
		return true;
	}

	bool MenuFlow::PauseDrive()
	{
		if (Screen != MenuScreen::Drive) return false;
		Open(MenuScreen::Pause);
		return true;
	}

	bool MenuFlow::Resume()
	{
		if (Screen != MenuScreen::Pause) return false;
		Show(MenuScreen::Drive);
		return true;
	}

	bool MenuFlow::DriveAgain()
	{
		if (Screen != MenuScreen::Results && Screen != MenuScreen::Pause) return false;
		Open(Mode == ChallengeMode::SetPiece ? MenuScreen::Build : MenuScreen::Drive);
		return true;
	}

	bool MenuFlow::NextJob(ChallengeMode Job)
	{
		if (Screen != MenuScreen::Results || Mode == ChallengeMode::FreePlay || !IsJobMode(Job)) return false;
		ResultsMode = Mode;
		Mode = Job;
		Open(MenuScreen::Setup);
		return true;
	}

	bool MenuFlow::ChangeSetup()
	{
		if (Screen != MenuScreen::Pause) return false;
		Open(MenuScreen::Setup);
		return true;
	}

	bool MenuFlow::QuitToTitle()
	{
		if (Screen != MenuScreen::Pause) return false;
		Show(MenuScreen::Title);
		return true;
	}

	bool MenuFlow::Back()
	{
		switch (Screen)
		{
		case MenuScreen::FirstStart:
		case MenuScreen::Title:
			return false;
		case MenuScreen::Jobs:
			Show(MenuScreen::Title);
			return true;
		case MenuScreen::Drive:
			return PauseDrive();
		case MenuScreen::Pause:
			return Resume();
		case MenuScreen::Results:
			if (Mode != ChallengeMode::FreePlay) return OpenJobs();
			// Free Drive's setup goes back to the title, as when it was first opened.
			From(MenuScreen::Setup) = MenuScreen::Title;
			Show(MenuScreen::Setup);
			return true;
		case MenuScreen::Setup:
			// Back to the results of the job before the one that "next job" chose.
			if (From(Screen) == MenuScreen::Results) Mode = ResultsMode;
			Show(From(Screen));
			return true;
		default:
			Show(From(Screen));
			return true;
		}
	}

	int NextTile(const std::vector<MenuTile>& Tiles, int Current, MenuDirection Direction)
	{
		const int Count = static_cast<int>(Tiles.size());
		if (Current < 0 || Current >= Count) return Current;
		const bool bSideways = Direction == MenuDirection::Left || Direction == MenuDirection::Right;
		const float Sign = Direction == MenuDirection::Left || Direction == MenuDirection::Up ? -1.0f : 1.0f;
		const MenuTile& From = Tiles[Current];
		int Best = Current;
		bool bBestOverlaps = false;
		float BestCost = 0.0f;
		for (int i = 0; i < Count; ++i)
		{
			const MenuTile& To = Tiles[i];
			if (i == Current || !To.bEnabled) continue;
			const float Dx = (To.X + To.W * 0.5f) - (From.X + From.W * 0.5f);
			const float Dy = (To.Y + To.H * 0.5f) - (From.Y + From.H * 0.5f);
			const float Along = Sign * (bSideways ? Dx : Dy);
			if (Along <= 0.0f) continue;
			const bool bOverlaps = bSideways
				? To.Y < From.Y + From.H && From.Y < To.Y + To.H
				: To.X < From.X + From.W && From.X < To.X + To.W;
			const float Cost = Along + 3.0f * std::fabs(bSideways ? Dy : Dx);
			const bool bBetter = Best == Current || (bOverlaps != bBestOverlaps ? bOverlaps : Cost < BestCost);
			if (!bBetter) continue;
			Best = i;
			bBestOverlaps = bOverlaps;
			BestCost = Cost;
		}
		return Best;
	}
}
