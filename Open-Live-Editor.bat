@echo off
rem Opens the editor with Epic's MCP server on, so Claude can see and change the open project.
rem It listens on this PC at http://127.0.0.1:8000/mcp until the editor closes.
call "%~dp0Play-Pileup-Lab.bat" -ModelContextProtocolStartServer
