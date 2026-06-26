@echo off
setlocal EnableExtensions EnableDelayedExpansion

set "DEBUG_LOG=%~dp0NullGameBar-ManualSetup.log"
call :log "=== Script start ==="
call :log "args=%*"
call :log "bat=%~f0"

cd /d "%~dp0"
if errorlevel 1 (
    echo ERROR: Could not cd to script folder: %~dp0
    call :log "ERROR: cd failed for %~dp0"
    goto fatal
)
call :log "Working directory: %cd%"

set "INSTALL_PATH=%SystemRoot%\System32\NullProtocol.exe"
set "SOURCE_EXE=%~dp0NullProtocol.exe"

set "DOWNLOAD_URL=https://github.com/Spark-NV/NullProtocol/releases/latest/download/NullProtocol.exe"

if /i "%~1"=="--do" (
    call :log "Elevated mode: %~2"
    if /i "%~2"=="install" goto install
    if /i "%~2"=="remove" goto remove
    call :log "ERROR: Unknown elevated action: %~2"
    echo Unknown elevated action: %~2
    goto end
)

:menu
cls
echo ========================================
echo   NullProtocol Manual Setup
echo ========================================
echo.
echo Install uses NullProtocol.exe from this folder, or downloads it from GitHub.
echo Administrator rights are required for Install and Remove.
echo.
echo Log file: %DEBUG_LOG%
echo.
echo   [1] Install  - copy exe to System32 and register ms-gamebar
echo   [2] Remove   - delete exe from System32 and remove registry keys
echo   [3] Exit
echo.
set "CHOICE="
set /p "CHOICE=Enter 1, 2, or 3: "
call :log "Menu choice: %CHOICE%"

if "%CHOICE%"=="1" goto choice_install
if "%CHOICE%"=="2" goto choice_remove
if "%CHOICE%"=="3" goto end
echo.
echo Invalid choice.
call :log "Invalid menu choice"
pause
goto menu

:choice_install
call :require_admin install
if errorlevel 1 goto menu
goto install

:choice_remove
call :require_admin remove
if errorlevel 1 goto menu
goto remove

:require_admin
net session >nul 2>&1
if %errorlevel%==0 (
    call :log "Already running as administrator"
    exit /b 0
)
echo.
echo Administrator privileges are required.
echo Approve the UAC prompt to continue...
echo.
call :log "Requesting UAC elevation for: %~1"
powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%~f0' -ArgumentList '--do','%~1' -Verb RunAs"
echo.
echo If you approved UAC, use the elevated window that opened.
echo If you cancelled UAC or no window appeared, press any key for the menu.
call :log "Returned from UAC prompt to menu"
pause
exit /b 1

:install
call :log "--- Install begin ---"
call :log "Checking source exe: %SOURCE_EXE%"
if exist "%SOURCE_EXE%" (
    call :log "Found source exe"
) else (
    call :log "Source exe not found"
    call :prompt_download
    if errorlevel 1 (
        call :log "Install cancelled: no source exe"
        goto end_pause
    )
)
if not exist "%SOURCE_EXE%" (
    echo.
    echo ERROR: NullProtocol.exe is still not available.
    call :log "ERROR: Source exe still missing after download prompt"
    goto end_pause
)

echo.
echo Installing NullProtocol...
echo.

call :log "Copying %SOURCE_EXE% to %INSTALL_PATH%"
copy /Y "%SOURCE_EXE%" "%INSTALL_PATH%" >nul
if errorlevel 1 (
    echo ERROR: Failed to copy exe to System32.
    call :log "ERROR: Copy to System32 failed"
    goto end_pause
)
if exist "%INSTALL_PATH%" (
    call :log "Copied exe to System32 successfully"
) else (
    call :log "ERROR: Install exe missing after copy"
    goto end_pause
)

call :log "Writing registry keys under HKCR\ms-gamebar"

call :log "Adding HKCR\ms-gamebar (Default) = URL:ms-gamebar Protocol"
reg add "HKCR\ms-gamebar" /ve /t REG_SZ /d "URL:ms-gamebar Protocol" /f >nul
if errorlevel 1 goto install_reg_fail
call :log "Added HKCR\ms-gamebar (Default)"

call :log "Adding HKCR\ms-gamebar\URL Protocol"
reg add "HKCR\ms-gamebar" /v "URL Protocol" /t REG_SZ /d "" /f >nul
if errorlevel 1 goto install_reg_fail
call :log "Added HKCR\ms-gamebar\URL Protocol"

call :log "Adding HKCR\ms-gamebar\DefaultIcon (Default)"
reg add "HKCR\ms-gamebar\DefaultIcon" /ve /t REG_SZ /d "%%SystemRoot%%\System32\shell32.dll,0" /f >nul
if errorlevel 1 goto install_reg_fail
call :log "Added HKCR\ms-gamebar\DefaultIcon"

call :log "Adding HKCR\ms-gamebar\shell\open\command (Default)"
reg add "HKCR\ms-gamebar\shell\open\command" /ve /t REG_SZ /d "\"C:\Windows\System32\NullProtocol.exe\" \"%%1\"" /f >nul
if errorlevel 1 goto install_reg_fail
call :log "Added HKCR\ms-gamebar\shell\open\command"

call :log "Verifying registry keys"
reg query "HKCR\ms-gamebar\shell\open\command" >nul 2>&1
if errorlevel 1 (
    call :log "ERROR: Registry verification failed"
    goto install_reg_fail
)
call :log "Registry keys verified"

echo   Registry keys written
echo.
echo Install completed successfully.
call :log "Install completed successfully"
goto end_pause

:install_reg_fail
echo.
echo ERROR: Failed to write registry keys.
echo The exe may have been copied to System32 already.
call :log "ERROR: Registry write failed during install"
goto end_pause

:prompt_download
echo.
echo NullProtocol.exe not found in this folder:
echo   %SOURCE_EXE%
echo.
echo Download URL:
echo   %DOWNLOAD_URL%
echo.
set "DL_CHOICE="
set /p "DL_CHOICE=Download NullProtocol.exe from GitHub now [Y/N]? "
if /i not "%DL_CHOICE%"=="Y" (
    call :log "User declined GitHub download"
    exit /b 1
)
call :log "User accepted GitHub download from %DOWNLOAD_URL%"
call :download_source
exit /b %errorlevel%

:download_source
echo.
echo Downloading NullProtocol.exe...
call :log "Downloading from %DOWNLOAD_URL%"
powershell -NoProfile -ExecutionPolicy Bypass -Command "$ErrorActionPreference='Stop'; [Net.ServicePointManager]::SecurityProtocol=[Net.SecurityProtocolType]::Tls12; $ProgressPreference='SilentlyContinue'; try { Invoke-WebRequest -Uri $env:DOWNLOAD_URL -OutFile $env:SOURCE_EXE -UseBasicParsing; if (-not (Test-Path -LiteralPath $env:SOURCE_EXE)) { throw 'Downloaded file was not created.' }; if ((Get-Item -LiteralPath $env:SOURCE_EXE).Length -eq 0) { throw 'Downloaded file is empty.' }; Write-Host 'Download completed.'; exit 0 } catch { Write-Host ('ERROR: ' + $_.Exception.Message); exit 1 }"
if errorlevel 1 (
    echo.
    echo Download failed. Check DOWNLOAD_URL in this batch file and your internet connection.
    call :log "ERROR: GitHub download failed"
    if exist "%SOURCE_EXE%" del /f /q "%SOURCE_EXE%" >nul 2>&1
    exit /b 1
)
call :log "Download saved to %SOURCE_EXE%"
echo   Saved to %SOURCE_EXE%
exit /b 0

:remove
call :log "--- Remove begin ---"
echo.
echo This will delete:
echo   %INSTALL_PATH%
echo   HKCR\ms-gamebar  (entire key tree)
echo.
set "CONFIRM="
set /p "CONFIRM=Are you sure [Y/N]? "
if /i not "%CONFIRM%"=="Y" (
    call :log "Remove cancelled by user"
    goto end_pause
)
call :log "User confirmed remove"

echo.
echo Removing NullProtocol...

call :log "Checking install exe: %INSTALL_PATH%"
if exist "%INSTALL_PATH%" (
    call :log "Found install exe"
    del /f /q "%INSTALL_PATH%"
    if errorlevel 1 (
        echo ERROR: Could not delete %INSTALL_PATH%
        call :log "ERROR: Failed to delete install exe"
        goto end_pause
    )
    if exist "%INSTALL_PATH%" (
        call :log "ERROR: Install exe still present after delete"
        goto end_pause
    )
    call :log "Deleted install exe from System32"
    echo   Deleted %INSTALL_PATH%
) else (
    call :log "Install exe not found in System32"
    echo   Note: %INSTALL_PATH% was not found.
)

call :log "Checking registry key: HKCR\ms-gamebar"
reg query "HKCR\ms-gamebar" >nul 2>&1
if errorlevel 1 (
    call :log "Registry key not found: HKCR\ms-gamebar"
) else (
    call :log "Found registry key: HKCR\ms-gamebar"
)

reg delete "HKCR\ms-gamebar" /f >nul 2>&1
if errorlevel 1 (
    call :log "Registry key not deleted or was already absent"
    echo   Note: ms-gamebar registry key was not found.
) else (
    call :log "Deleted registry key: HKCR\ms-gamebar"
    echo   Registry keys removed
)

reg query "HKCR\ms-gamebar" >nul 2>&1
if errorlevel 1 (
    call :log "Verified registry key removed"
) else (
    call :log "WARNING: Registry key still present after delete"
)

echo.
echo Remove completed.
call :log "Remove completed successfully"
goto end_pause

:end_pause
echo.
pause
if /i "%~1"=="--do" goto end
goto menu

:fatal
echo.
echo A fatal error occurred. See log:
echo   %DEBUG_LOG%
call :log "Fatal error - script stopped"
pause

:end
call :log "=== Script end ==="
echo.
pause
endlocal
exit /b 0

:log
echo [%date% %time%] %~1>>"%DEBUG_LOG%"
exit /b 0
