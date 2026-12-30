@echo off
setlocal
cd /d "%~dp0"
set "OCD=C:\test\xpack-openocd-0.12.0-7\bin\openocd.exe"
if not exist "%OCD%" goto erreur
certutil -hashfile nc1601-diag.bin SHA256 | findstr /i "757727712be1b1a25cc641b22143029f58f30ea76621bfa16e68b3b0d47ba775" >nul
if errorlevel 1 goto erreur
set "ARGS=-f interface/stlink.cfg -c "transport select swd" -f target/numicro.cfg -c "adapter speed 100""
"%OCD%" %ARGS% -c "program nc1601-diag.bin 0x00000000 verify reset exit"
if errorlevel 1 goto erreur
echo Flash verifie. Controle du programme en RAM...
"%OCD%" %ARGS% -c "init; halt; wait_halt 2000; echo COMPTEUR_A; echo [read_memory 0x2000005c 32 1]; resume; sleep 500; halt; wait_halt 2000; echo COMPTEUR_B; echo [read_memory 0x2000005c 32 1]; echo PORTS_P0_P1_P2_P3_P4; echo [read_memory 0x20000060 32 5]; resume; shutdown"
if errorlevel 1 goto erreur
echo Les deux compteurs doivent etre differents.
pause
exit /b 0
:erreur
echo Echec. Conserver la sortie complete.
pause
exit /b 1
