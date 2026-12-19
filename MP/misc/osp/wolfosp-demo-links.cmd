@echo off
rem A click on a demo on wolfosp.com plays it in this folder's WolfOSP, or no
rem longer (README-WolfOSP.txt, "Demos from wolfosp.com"). For your Windows user
rem only, without administrator rights. The Windows setup does this by itself.
setlocal
set "KEY=HKCU\Software\Classes\wolfosp"
if not exist "%~dp0WolfOSP.x86.exe" goto unzip
echo Demos from wolfosp.com:
echo.
echo   1  play them in this folder's WolfOSP
echo   2  don't play them in WolfOSP any more
echo   3  change nothing
echo.
choice /c 123 /n /m "Press 1, 2 or 3: "
if not errorlevel 1 goto :eof
if errorlevel 3 goto :eof
if errorlevel 2 goto remove
rem (the carets keep the folder's name inside cmd's own quotes, whatever is in it)
reg add "%KEY%" /ve /d "URL:WolfOSP demo" /f >nul || goto failed
reg add "%KEY%" /v "URL Protocol" /d "" /f >nul || goto failed
reg add "%KEY%\shell\open\command" /ve /d ^"\"%~dp0WolfOSP.x86.exe\" --demo-link \"%%1\"^" /f >nul || goto failed
echo Done. Run this again after you moved the folder.
goto end
:remove
reg delete "%KEY%" /f >nul 2>nul
echo Done.
goto end
:unzip
echo WolfOSP.x86.exe isn't next to this file: unzip the whole WolfOSP zip first.
goto end
:failed
echo Windows didn't take the change.
:end
echo.
pause
