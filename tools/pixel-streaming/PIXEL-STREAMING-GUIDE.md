# Pileup Lab — Pixel Streaming Guide

One packaged build (`dist\Win64\Windows\`) works in **two ways**:
- **Local low-spec (no Editor):** Run [`Play-Pileup-Lab-Standalone.bat`](../../Play-Pileup-Lab-Standalone.bat) on your Snapdragon X laptop (`-dx11`, 1280×720, low scalability).
- **60 FPS Browser Streaming:** Run [`Start-Pixel-Streaming-Host.bat`](Start-Pixel-Streaming-Host.bat) on an x64 GPU PC (or upload to a 1-click streaming host) and open the URL in Chrome/Edge.

---

## Option 1 — £0 Streaming via Brother's Gaming / RTX PC + Tailscale

1. **On both PCs:** Install free [Tailscale](https://tailscale.com/) and share the host PC's Tailscale IP (no router port-forwarding needed).
2. **On your brother's GPU PC:**
   - Copy the packaged `dist\Win64\Windows\` folder (or `git clone https://github.com/hectorfitch-coder/GameDev`).
   - Install Epic's MIT signalling server once:
     ```powershell
     git clone https://github.com/EpicGames/PixelStreamingInfrastructure.git tools\pixel-streaming\PixelStreamingInfrastructure
     ```
   - Double-click **`tools\pixel-streaming\Start-Pixel-Streaming-Host.bat`**.
3. **On your Snapdragon laptop:** Open `http://<brother-tailscale-ip>` in Chrome or Edge and play at 60 FPS with keyboard, mouse, or controller.

> **Firewall note:** Allow TCP port `80` (web UI) and UDP WebRTC ports on Tailscale's private network if Windows Firewall prompts.

---

## Option 2 — 1-Click Cloud Pixel Streaming Hosts (No AWS Setup)

When your brother's PC isn't on, zip `dist\Win64\Windows\` and upload to any managed UE5 streaming host (pay-as-you-go only while playing):
- **Arcware** (`arcware.com`)
- **Eagle 3D Streaming** (`eagle3dstreaming.com`)
- **Vagon Streams** (`vagon.io`)

Recommended launch arguments on managed hosts:
```text
-dx12 -RenderOffscreen -ResX=1920 -ResY=1080 -AudioMixer -PixelStreamingEncoderCodec=H264
```
*(Managed hosts automatically inject `-PixelStreamingURL=...`.)*

---

## Optional High-Fidelity Upgrade (DX12 / Lumen / Nanite)

Because `Config/DefaultEngine.ini` keeps both `PCD3D_SM5` and `PCD3D_SM6`, you can uncomment the Desktop RTX block in `Config/DefaultEngine.ini` on an RTX workstation later for full Lumen/Nanite visual fidelity while streaming.
