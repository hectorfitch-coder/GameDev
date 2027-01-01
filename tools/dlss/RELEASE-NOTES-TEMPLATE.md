<!-- Fill in every [bracket], check that the rest is still true, then delete this line. -->

**[One line: what this version is.]** [Say what has and has not been tried on an RTX card.]

**No RTX card?** Use the normal [test build 3](https://github.com/hectorfitch-coder/GameDev/releases/tag/test-3) instead. That is a different download from DLSS and SUV test 3.

This game contains blood and gore.

By playing, you accept `PLAYER-TERMS.txt` and the licences in the `Licences` folder, both in the download.

**New since [last version]**
- **[Area]:** [change]

**Needs** Windows 10 20H1 or later, an RTX card and NVIDIA driver 536.99 or later. Frame generation needs an RTX 40 or 50 card. About 21 GB of free space is needed to join and unpack. It also needs the Microsoft Visual C++ Redistributable (x64) 14.50.35719 or later: https://aka.ms/vc14/vc_redist.x64.exe. The launcher tells you if yours is missing or too old.

**To play**
1. Download every `Pileup-Lab-DLSS-Win64.zip.00x` part and `Join-And-Extract.bat` below into one new, empty folder. Don't mix them with files from another version, because the names are the same.
2. Double-click `Join-And-Extract.bat` and wait for it to finish.
3. In Windows, turn on Settings > System > Display > Graphics > Hardware-accelerated GPU scheduling, then restart. Frame generation needs it.
4. Open the new `Pileup-Lab-DLSS` folder and double-click `Play-Pileup-Lab-DLSS.bat`. That is the normal launcher for RTX cards. If cars are missing or look wrong, use `Play-Pileup-Lab-DLSS-Safe.bat` instead. Starting the game any other way leaves DLSS off.
5. To drive the destructible SUV, press **H** while staging until the top line says "Hero: Destructible SUV".

Windows may warn that the app is unrecognised, because it isn't signed.

**Please check the cars first**

Please check that every car is there and painted. [Say whether the cars have been checked on an RTX card.] If any are missing or look wrong, close the game and start `Play-Pileup-Lab-DLSS-Safe.bat`, which draws them the old way and is the way back if anything looks wrong. Please say if you needed it.

[Say whether the first hit on each car model stutters on an RTX card, and whether the Safe launcher avoids it.]

**Optional: the speed test**

Double-click `Speed-Test.bat` and leave the PC alone. It should take four to five minutes. [Say where it has run to the end.] The game closes by itself and a folder opens. Send back the newest text file and the pictures with the same number in their names. They are in `VehicleDestructionSandbox\Saved\SpeedTest`, inside the `Pileup-Lab-DLSS` folder, and show which settings cost the most on your card.

If it crashes partway, please send the text file anyway. It names the step it had reached.

**Speed so far**

[Which PC, DX11 or DX12, settings, DLSS on or off, and how many runs.]

| Crash | [Last version] | This build |
|---|---|---|
| [Crash] | [fps] | [fps] |

If the game is slow when you look at the city, lower View distance in the menu. The launcher starts at a low view distance, but graphics settings you have saved in the game replace it.

**Checked on this package:** [list]

**Not tested:** [list]

**Known faults**
- [fault]

**Please report**
- Graphics card, screen resolution and DLSS mode.
- Frame rate while driving and during a crash, with and without frame generation, and with and without nitro (**Shift**).
- Anything that flickers, smears or looks wrong, and whether it crashes.

**F8** switches DLSS on and off. Neural Rendering (**F10**) is off and does nothing yet. Please don't add NVIDIA files from other sites. NVIDIA's software in this download is covered by NVIDIA's licence, in the `Licences` folder. NVIDIA does not endorse this game.
