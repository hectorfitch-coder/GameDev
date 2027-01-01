# Playing a packaged build in Chrome from an AWS server

Used on 1 January 2027 for test 5. It took about 12 minutes from starting the server to a playable link, most of it `npm install`, and cost
about $0.75 for 25 minutes. **Agree the cost with the owner before every run.** The game already has Unreal's PixelStreaming2 plugin in it.
The browser player is Epic's own (EpicGamesExt/PixelStreamingInfrastructure, MIT, branch UE5.8), downloaded on the server.

1. Make a temporary security group that allows TCP 22 and UDP 1024-65535 from the player's own IP address only. Put its id in `run.py`,
   and set the shut-off times there (75 minutes was used, with the guard at 77).
2. Make a throwaway key with `ssh-keygen`, and paste the public half into `stream-1-install.ps1`.
3. `launch` and `guard` as in the README, then run `stream-1-install.ps1`. **Check it prints a deadline and `Ready`.** Then run
   `1-download-build.ps1`.
4. Wait for `ssh ready` in `C:\vds\ssh.log` and `web ready True True` in `C:\vds\web.log`. Read the server's host key through `run.py`, not
   over SSH, and put it in a known_hosts file.
5. Copy `stream-peer.json` to `C:\vds\peer.json`, run `stream-2-prepare.ps1`, restart the server, then run `3-check-desktop.ps1`.
6. Run `stream-3-start.ps1`. On the player's PC keep this open: `ssh -N -L 127.0.0.1:8099:127.0.0.1:8080 Administrator@<server>`.
7. Play at `http://localhost:8099/player.html?AutoConnect=true&AutoPlayVideo=true&HoveringMouse=false&WebRTCFPS=60`. If it says it is waiting
   for a streamer, reload once the game has started. Going through localhost is what lets Chrome use controllers, and needs no password.
8. Copy off the log and `GameUserSettings.ini`, run `kill`, then delete the security group once the server has terminated.

Frame generation is switched off for streaming. `WebRTCFPS=60` did not cap the stream: 83 frames a second still arrived. The connection's
delay is not recorded, so open the player's own statistics panel next time. Google's public STUN server sees both addresses.
The scripts were tidied after the run and have not been run in exactly this form. A controller was not tried.
