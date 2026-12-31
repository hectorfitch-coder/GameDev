# AirGPU: a second PC for building and testing

Use: build the DLSS version there while the laptop builds the normal game, upload releases from there, and
check frame rate on an NVIDIA card. Prices are from AirGPU's own pages on 31 December 2026, in US dollars before
tax, for its cheapest US regions: https://airgpu.com/pricing

## Part 1: the owner does this

1. **Sign up at airgpu.com and add credit.**
2. **Create a machine.** GPU: L4 with 8 vCPUs and 32 GB of memory. On demand is from $1.95 an hour; spare capacity is
   from $1.10 but can be interrupted. Storage: 200 GB, $14 a month, charged daily (about $0.47) until the machine is
   deleted, also while it is stopped. Storage can be increased later but not reduced. Region: London is nearest, but
   costs more than the US prices here.
3. **Start it and connect** the way AirGPU shows you.
4. **Install Tailscale** on the AirGPU PC and on the laptop, from https://tailscale.com/download, and sign in to
   the same account on both. This links them privately, with no port open to the internet.
5. **Turn on remote commands.** On the AirGPU PC, right-click Start, choose Terminal (Admin), and run these one at a time:

   ```powershell
   Add-WindowsCapability -Online -Name OpenSSH.Server~~~~0.0.1.0
   ```
   ```powershell
   Set-Service sshd -StartupType Automatic; Start-Service sshd
   ```
   ```powershell
   Set-NetFirewallRule -Name OpenSSH-Server-In-TCP -RemoteAddress 100.64.0.0/10
   ```
   ```powershell
   whoami; tailscale ip -4
   ```

   The third line lets only Tailscale addresses connect. Give Claude what the last one prints: a user name and an
   address starting with 100.
6. **Add the laptop's public key** when Claude gives it to you, using the command that comes with it. A public key is
   not a secret. Never send a password.
7. **Install the Epic Games Launcher,** sign in, and install Unreal Engine **5.9.0**.
8. **Sign in to GitHub:** install GitHub CLI and run `gh auth login`.
9. **Leave the machine on** while Claude works. Stopping it ends the hourly charge only. **When the work is finished,
   delete the machine** to end the storage charge too. Before that, Claude checks that everything worth keeping is on
   GitHub or the laptop, because deleting it cannot be undone.

## Part 2: Claude does this over SSH from the laptop

1. Check: `nvidia-smi`, free space, memory, engine version (build 61469031).
2. Install Git, the Visual Studio C++ build tools and PowerShell 7 with winget.
3. Clone the repository and switch to `feature/dlss` once it includes the released game code.
4. Get the content that is not in Git, about 32 GB. Ask the owner to add these to the project from their own Fab
   library, so they come from Epic and not over the laptop's connection: City Sample Buildings (15 GB), Vehicles
   (8 GB) and Crowd (6 GB). Copy the rest from the laptop: `SubstrateMaterials` (3 GB), `VDSVehicles`,
   `AnimStarterPack` and `VDSWorld`. Compare file counts with the laptop before building.
5. Copy NVIDIA's plugin zip and the logo from the laptop. Then run `tools\dlss\Setup-DLSS.ps1` and
   `tools\dlss\Build-DLSS.ps1`.
6. Run the automated crash test, normal and with `-VDSFirstPersonTest`. A game needs a signed-in desktop, so start
   it with a scheduled task that runs in the owner's session.
7. Record: does DLSS switch on, does frame generation (or the reason it does not), frame rate, and the logo on the
   credits page.

## Rules

- Fab content, NVIDIA files, keys and account details never go into Git.
- NVIDIA's licence limits DLSS "cloud service" use to systems running NVIDIA vGPU software. Use this machine only for
  the owner's own building and testing. Do not stream a DLSS build to other people from it.
- Only NVIDIA-supplied files. No unofficial `nvngx_dlssnr.dll`.
