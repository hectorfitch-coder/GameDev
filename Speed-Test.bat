@echo off
echo Pileup Lab speed test: ten to fifteen minutes. Leave the game window in front and do not touch the mouse or keyboard.
echo The game closes by itself, then a folder opens. Send back the newest text file and the pictures with the same number in their names.
call "%~dp0Play-Pileup-Lab-DLSS.bat" -VDSSpeedTest -VDSSpeedTestShot
if errorlevel 1 exit /b 1
pause
