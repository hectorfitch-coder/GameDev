# Pictures of, and key presses to, one window. Used by Test-Extras.ps1 and Test-Scene.ps1.
Add-Type -AssemblyName System.Drawing
if (-not ('VDSWindow' -as [type])) {
    Add-Type 'using System; using System.Runtime.InteropServices; public static class VDSWindow {
        public struct Rect { public int Left, Top, Right, Bottom; }
        [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr w, out Rect r);
        [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr w, IntPtr dc, uint flags);
        [DllImport("user32.dll")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr c);
            [DllImport("user32.dll")] public static extern IntPtr GetWindowDpiAwarenessContext(IntPtr w);
        [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr w);
        [DllImport("user32.dll")] public static extern uint MapVirtualKey(uint key, uint type);
        [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr w, uint m, IntPtr a, IntPtr b); }'
}

# Saves a picture of one window only, even when others cover it. Returns $false if it is blank or there is no window.
function Save-Window([IntPtr]$Window, [string]$Path) {
    # Measured the way the window measures itself. Otherwise, on a scaled screen, the picture is mostly blank.
    [VDSWindow]::SetThreadDpiAwarenessContext([VDSWindow]::GetWindowDpiAwarenessContext($Window)) | Out-Null
    $Rect = [VDSWindow+Rect]::new()
    if (-not [VDSWindow]::GetClientRect($Window, [ref]$Rect) -or $Rect.Right -lt 100 -or $Rect.Bottom -lt 100) { return $false }
    $Picture = [Drawing.Bitmap]::new($Rect.Right, $Rect.Bottom); $Graphics = [Drawing.Graphics]::FromImage($Picture); $Dc = $Graphics.GetHdc()
    $Ok = [VDSWindow]::PrintWindow($Window, $Dc, 3) # 3: the inside of the window, including what the graphics card drew
    $Graphics.ReleaseHdc($Dc); $Graphics.Dispose()
    $Light = 0.0; foreach ($X in 1..19) { foreach ($Y in 1..19) { $Light = [math]::Max($Light, [double]$Picture.GetPixel($Rect.Right * $X / 20, $Rect.Bottom * $Y / 20).GetBrightness()) } }
    if ($Ok -and $Light -gt 0.05) { $Picture.Save($Path) } else { $Ok = $false }
    $Picture.Dispose(); $Ok
}

# Presses a key (F5 is 0x74) in one window only, long enough for a slow frame to see it.
function Send-Key([IntPtr]$Window, [int]$Key) {
    $Scan = [int64][VDSWindow]::MapVirtualKey($Key, 0) -shl 16
    [VDSWindow]::SetForegroundWindow($Window) | Out-Null
    [VDSWindow]::PostMessage($Window, 0x100, $Key, [IntPtr]($Scan -bor 1)) | Out-Null
    Start-Sleep -Milliseconds 400
    [VDSWindow]::PostMessage($Window, 0x101, $Key, [IntPtr]($Scan -bor 0xC0000001L)) | Out-Null
}

# How different two pictures are, from 0 to 1, leaving out the text at the top and bottom.
function Compare-Picture([string]$One, [string]$Two) {
    $A = [Drawing.Bitmap]::new($One); $B = [Drawing.Bitmap]::new($Two); $Sum = 0.0; $Count = 0
    if ($A.Size -eq $B.Size) {
        foreach ($X in 1..39) { foreach ($Y in 13..34) {
            $P = $A.GetPixel($A.Width * $X / 40, $A.Height * $Y / 40); $Q = $B.GetPixel($A.Width * $X / 40, $A.Height * $Y / 40)
            $Sum += ([math]::Abs($P.R - $Q.R) + [math]::Abs($P.G - $Q.G) + [math]::Abs($P.B - $Q.B)) / 765; $Count++
        } }
    }
    $A.Dispose(); $B.Dispose(); if ($Count) { [math]::Round($Sum / $Count, 3) } else { 1.0 }
}
