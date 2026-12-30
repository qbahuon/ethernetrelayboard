@echo off
setlocal
cd /d "%~dp0"
set "OCD=C:\test\xpack-openocd-0.12.0-7\bin\openocd.exe"
if not exist "%OCD%" goto erreur
certutil -hashfile nc1601-diag.bin SHA256 | findstr /i "c7a923129b423f4180cdeb1707bbd847f9be529a75a5c3d4dfd5bab248a50492" >nul
if errorlevel 1 goto erreur
set "ARGS=-f interface/stlink.cfg -c "transport select swd" -f target/numicro.cfg -c "adapter speed 100""
"%OCD%" %ARGS% -c "program nc1601-diag.bin 0x00000000 verify reset exit"
if errorlevel 1 goto erreur
echo Flash verifie. Controle du programme en RAM...
"%OCD%" %ARGS% -f controle-repos.tcl
if errorlevel 1 goto erreur
pause
exit /b 0
:erreur
echo Echec. Conserver la sortie complete.
pause
exit /b 1
