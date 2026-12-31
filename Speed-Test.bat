@echo off
echo Pileup Lab speed test: about three minutes. Leave the game window in front and do not touch the mouse or keyboard.
echo The game closes by itself, then a folder opens. Send back the newest SpeedTest text file in it.
call "%~dp0Play-Pileup-Lab-DLSS.bat" -VDSSpeedTest
pause
