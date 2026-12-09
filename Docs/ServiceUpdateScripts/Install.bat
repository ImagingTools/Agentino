@echo off
rem Install script of an update of an Agentino service (Windows).
rem
rem The archive of a version (*.zip, uploaded to the folder of the version on the server) holds this script
rem next to the files of the service. The agent downloads the archive into a temporary folder, stops the
rem service, unpacks the archive there, finds this script (the Install.bat nearest to the root of the archive)
rem and runs it with the folder of the executable of the service as the argument:
rem
rem     cmd.exe /d /s /c ""<temporary folder>\Install.bat" "<folder of the service>""
rem
rem The script copies the content of its folder (the files next to it and below, except the install scripts)
rem into the folder of the service, keeping the subfolders, and removes its temporary folder. Then the agent
rem starts the service again.
rem
rem Exit code: 0 - the update is installed; otherwise the update fails, the agent starts the service again
rem and reports the last lines of the output of the script.
rem
rem The agent stops the processes using the files of the service before it runs the script. A file still in
rem use (e.g. a plugin of the service loaded by the agent) cannot be removed, but it can be renamed: it is
rem renamed to "<name>.old" and the new file is copied next to it. The agent fails the update if a file renamed
rem so is used by another process than the agent itself: that process runs the old file.
rem Hidden and system files of the archive are not copied (for /r does not list them).

setlocal EnableExtensions DisableDelayedExpansion

if "%~1"=="" (
	echo Usage: %~nx0 "<folder of the service>"
	exit /b 2
)

rem The folder of the service, without the trailing backslash
set "TARGET_DIR=%~f1"
if "%TARGET_DIR:~-1%"=="\" set "TARGET_DIR=%TARGET_DIR:~0,-1%"

if not exist "%TARGET_DIR%\" (
	echo The folder of the service "%TARGET_DIR%" does not exist
	exit /b 2
)

rem The folder of the script: the content of the archive (without the trailing backslash)
set "SOURCE_DIR=%~dp0"
set "SOURCE_DIR=%SOURCE_DIR:~0,-1%"
set "SCRIPT_FILE=%~f0"

if /i "%SOURCE_DIR%"=="%TARGET_DIR%" (
	echo The script must be run from the unpacked archive, not from the folder of the service
	exit /b 2
)

echo Installing "%SOURCE_DIR%" into "%TARGET_DIR%"

set "FAILED="
for /r "%SOURCE_DIR%" %%F in (*) do (
	set "SOURCE_FILE=%%~fF"
	call :InstallFile || set "FAILED=1"
)

if defined FAILED (
	echo The update is not installed completely
	exit /b 1
)

echo The update is installed

rem The temporary folder of the archive (with this script) is removed. "(goto)" ends the script first, the
rem rest of the line has been read already: cmd.exe does not look for the removed file again.
cd /d "%TARGET_DIR%"
(goto) 2>nul & rmdir /s /q "%SOURCE_DIR%" >nul 2>&1 & exit /b 0


rem Copy the file SOURCE_FILE into the same subfolder of the folder of the service.
:InstallFile
if /i "%SOURCE_FILE%"=="%SCRIPT_FILE%" exit /b 0
if /i "%SOURCE_FILE%"=="%SOURCE_DIR%\Install.sh" exit /b 0

call set "RELATIVE_PATH=%%SOURCE_FILE:%SOURCE_DIR%=%%"
set "TARGET_FILE=%TARGET_DIR%%RELATIVE_PATH%"

for %%D in ("%TARGET_FILE%") do if not exist "%%~dpD" mkdir "%%~dpD" >nul 2>&1

if exist "%TARGET_FILE%" call :ReleaseFile

copy /y /b "%SOURCE_FILE%" "%TARGET_FILE%" >nul
if errorlevel 1 (
	echo Unable to copy "%RELATIVE_PATH:~1%"
	exit /b 1
)

echo   "%RELATIVE_PATH:~1%"
exit /b 0


rem Remove the file TARGET_FILE of the service; a file in use is renamed to "<name>.old".
:ReleaseFile
attrib -r "%TARGET_FILE%" >nul 2>&1
del /f /q "%TARGET_FILE%" >nul 2>&1
if not exist "%TARGET_FILE%" exit /b 0

if exist "%TARGET_FILE%.old" del /f /q "%TARGET_FILE%.old" >nul 2>&1
for %%N in ("%TARGET_FILE%") do ren "%TARGET_FILE%" "%%~nxN.old" >nul 2>&1
if not exist "%TARGET_FILE%" echo   "%RELATIVE_PATH:~1%" is in use: renamed to "%RELATIVE_PATH:~1%.old"
exit /b 0
