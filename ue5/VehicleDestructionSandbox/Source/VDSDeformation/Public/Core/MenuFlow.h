// Which menu screen is up, where Back goes, and moving between tiles. See docs/menus.md.
#pragma once

#include "ChallengeRules.h"
#include <cstdint>
#include <vector>

namespace VDS
{
	enum class MenuScreen : uint8_t { FirstStart, Title, Jobs, Setup, Build, Drive, Results, Pause, Options, EnterCode };
	constexpr int MenuScreenCount = 10;

	enum class MusicState : uint8_t { Menu, Driving, Results };

	/**
	 * Holds the screen. Each move returns false, and changes nothing, where it is not allowed. The mode of what is being
	 * set up or played is FreePlay for Free Drive; Pile-Up, Rush Hour and Set Piece are jobs.
	 */
	class VDS_CORE_API MenuFlow
	{
	public:
		explicit MenuFlow(bool bFirstStart = false) : Screen(bFirstStart ? MenuScreen::FirstStart : MenuScreen::Title) {}

		MenuScreen GetScreen() const { return Screen; }
		MusicState GetMusic() const { return Music; }
		ChallengeMode GetMode() const { return Mode; }

		/** FirstStart to Drive: a rolling crash in Pile-Up. */
		bool Begin();
		/** From Title or Results. */
		bool OpenJobs();
		/** Jobs to Setup. */
		bool ChooseJob(ChallengeMode Job);
		/** Jobs to Drive with the last setup, or to Build for Set Piece. */
		bool QuickDrive(ChallengeMode Job);
		/** Title to Setup. */
		bool OpenFreeDrive();
		/** From Title. */
		bool OpenEnterCode();
		/** EnterCode to Setup of the job the code names. */
		bool AcceptCode(ChallengeMode Job);
		/** From Title or Pause. */
		bool OpenOptions();
		/** Setup to Build. */
		bool OpenBuild();
		/** From Build, or from Setup except in Set Piece. */
		bool StartDrive();
		/** Drive to Results. */
		bool FinishRun();
		/** Drive to Pause. */
		bool PauseDrive();
		/** Pause to Drive. */
		bool Resume();
		/** From Results or Pause: to Drive, or to Build for Set Piece. */
		bool DriveAgain();
		/** Results to Setup of another job. Not after Free Drive. */
		bool NextJob(ChallengeMode Job);
		/** Pause to Setup. */
		bool ChangeSetup();
		/** Pause to Title. */
		bool QuitToTitle();
		bool Back();

	private:
		void Show(MenuScreen Next);
		/** Shows Next, and notes that Back from it comes here. */
		void Open(MenuScreen Next);
		MenuScreen& From(MenuScreen Of) { return Openers[static_cast<int>(Of)]; }

		MenuScreen Screen;
		MusicState Music = MusicState::Menu;
		ChallengeMode Mode = ChallengeMode::FreePlay;
		ChallengeMode ResultsMode = ChallengeMode::FreePlay; // of the run on Results, to come back to
		MenuScreen Openers[MenuScreenCount] = {}; // where each was opened from
	};

	/** A tile on a menu, with y down the screen and x, y its top left corner. */
	struct MenuTile
	{
		float X = 0.0f;
		float Y = 0.0f;
		float W = 0.0f;
		float H = 0.0f;
		bool bEnabled = true;
	};

	enum class MenuDirection : uint8_t { Left, Right, Up, Down };

	/** The tile a press moves to from Current. Current again if there is none that way. */
	VDS_CORE_API int NextTile(const std::vector<MenuTile>& Tiles, int Current, MenuDirection Direction);
}
