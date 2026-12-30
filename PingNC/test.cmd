@echo off
setlocal
cd /d "%~dp0"
set "OCD=C:\test\xpack-openocd-0.12.0-7\bin\openocd.exe"
set OPT=-f interface/stlink.cfg -c "transport select swd" -f target/numicro.cfg -c "adapter speed 100"
choice /c ON /m "Remplacer Repos V2 par le test ping (sans charges, 3.3V ST-Link debranche)"
if errorlevel 2 exit /b
"%OCD%" %OPT% -c "program nc1601-ping.bin 0x00000000 verify reset exit" > resultat.txt 2>&1
if errorlevel 1 goto failed
findstr /c:"Verified OK" resultat.txt >nul || goto failed
echo Flash verifie. Attente du lien Ethernet...
timeout /t 6 /nobreak >nul
ping.exe -4 -n 4 -w 1500 192.168.1.150 >> resultat.txt 2>&1
"%OCD%" %OPT% -f check.tcl >> resultat.txt 2>&1
goto done
:failed
echo Flash non confirme. Test interrompu.
:done
type resultat.txt
pause
