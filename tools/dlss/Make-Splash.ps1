<#
.SYNOPSIS
  Draws the start-up picture for the DLSS build: the game's name, NVIDIA's logo and a short notice.
.DESCRIPTION
  This script is the picture's editable source. The result holds NVIDIA's logo, so it stays out of Git, as the logo does.
  Build-DLSS.ps1 runs it and puts the result in the package as Content\Splash\Splash.bmp, where the packaged game looks for it.
  Unreal shows it at its real size in screen pixels, whatever the Windows scaling, so the small text is large enough for 150%.
  The logo is copied pixel for pixel. Its own background is black, so the picture's is too.
#>
param([Parameter(Mandatory)][string]$Logo, [Parameter(Mandatory)][string]$Out)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$Width = 1200; $Height = 640
$Mark = [Drawing.Bitmap]::new((Resolve-Path -LiteralPath $Logo).Path)
$Picture = [Drawing.Bitmap]::new($Width, $Height, [Drawing.Imaging.PixelFormat]::Format24bppRgb)
$Draw = [Drawing.Graphics]::FromImage($Picture)
$Draw.Clear([Drawing.Color]::Black)
$Draw.TextRenderingHint = 'AntiAliasGridFit'
$White = [Drawing.SolidBrush]::new([Drawing.Color]::White); $Grey = [Drawing.SolidBrush]::new([Drawing.Color]::FromArgb(200, 200, 200))
$Title = [Drawing.Font]::new('Segoe UI', 120, [Drawing.FontStyle]::Bold, [Drawing.GraphicsUnit]::Pixel)
$Small = [Drawing.Font]::new('Segoe UI', 24, [Drawing.FontStyle]::Regular, [Drawing.GraphicsUnit]::Pixel)
$Draw.DrawString('Pileup Lab', $Title, $White, 50, 40)
# The wording of the credits page.
$Notice = "Pileup Lab uses NVIDIA DLSS.`n$([char]0xA9) NVIDIA Corporation. All rights reserved.`nThis is not an NVIDIA product and`nNVIDIA does not endorse it."
$Draw.DrawString($Notice, $Small, $Grey, 70, 390)
$Draw.Dispose()
$X = $Width - $Mark.Width - 10; $Y = $Height - $Mark.Height - 15
for ($Row = 0; $Row -lt $Mark.Height; $Row++) { for ($Column = 0; $Column -lt $Mark.Width; $Column++) {
    $Pixel = $Mark.GetPixel($Column, $Row)
    if ($Pixel.A -ne 255) { throw 'The logo has see-through parts, which this picture cannot hold unchanged.' }
    $Picture.SetPixel($X + $Column, $Y + $Row, $Pixel)
} }
New-Item -ItemType Directory -Force (Split-Path $Out) | Out-Null
$Picture.Save($Out, [Drawing.Imaging.ImageFormat]::Bmp)
$Picture.Dispose(); $Mark.Dispose()
