# Pileup Lab: instructions for the agent updating a player's PC

You are on a Windows x64 PC with an NVIDIA RTX card, whose owner wants the newest playable version of
Pileup Lab. Follow this page only.

## Which files are the right ones

- **The game is on the Releases page:** https://github.com/hectorfitch-coder/GameDev/releases
  Use the newest release that has `Pileup-Lab-Win64.zip.001` and the numbered parts after it.
- **Do not** play or package a `git clone`, or the green "Code" download. The city, cars and people are
  licensed, so they are not in the source, and that copy looks much worse.
- **Do not** mix parts from two releases, or copy files from the source into the game folder.
- Unreal Engine is not needed.

## Install or update

1. Tell the owner it will download about 5.5 GB and needs about 21 GB free, and get their OK. Ask where to
   put it if `<home>\Pileup-Lab` does not suit them.
2. Get the updater. In a clone, run `git pull` and use `tools\update\Update-Pileup-Lab.ps1`. Without one,
   download just that file:
   https://raw.githubusercontent.com/hectorfitch-coder/GameDev/main/tools/update/Update-Pileup-Lab.ps1
   Read it before you run it.
3. See what is newest. This changes nothing:

       powershell -ExecutionPolicy Bypass -File .\Update-Pileup-Lab.ps1 -CheckOnly

4. Install it:

       powershell -ExecutionPolicy Bypass -File .\Update-Pileup-Lab.ps1

The updater checks every part against GitHub's checksum, puts each version in its own folder, and copies
saved layouts and settings from the version in use, if it installed that one. If the download stops, run
it again: it carries on. The first time, it does not know about a copy that was unpacked by hand, so copy
that copy's `VehicleDestructionSandbox\Saved` folder across yourself, leaving out `Logs` and `Crashes`.

## Check it worked

1. The last lines name the version and its folder. `current-version.txt` holds the same version.
2. Start `Play-Pileup-Lab-MAX-RTX.bat` from that folder. Windows may warn that the app is not signed: let
   the owner decide.
3. Press Enter, then hold W. City buildings, detailed cars and people should all be visible. Plain
   coloured boxes instead mean the wrong copy was started.
4. Only then offer to delete the older version's folder. Ask first.

## Report back

Give the owner these to pass on: the version, graphics card and driver (`nvidia-smi`), screen resolution,
how smooth it was, and anything that looked wrong. If it crashed, add the newest file in
`VehicleDestructionSandbox\Saved\Logs`. Check it for personal details such as the Windows user name first.

## Leave alone

- Do not change the game's source, push to the repository or publish a release.
- DLSS will come as its own release. Do not add it by hand, and ignore `AGENT-DLSS5-HANDOFF.md`.
- Do not download NVIDIA files from anywhere except NVIDIA.
