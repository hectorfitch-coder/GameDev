@echo off
echo Pileup Lab speed test: about four minutes. Leave the game window in front and do not touch the mouse or keyboard.
echo The game closes by itself, then a folder opens. Send back everything in it: one text file and a few pictures.
call "%~dp0Play-Pileup-Lab-DLSS.bat" -VDSSpeedTest -VDSSpeedTestShot
pause
