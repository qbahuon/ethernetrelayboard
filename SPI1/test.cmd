@echo off
cd /d "%~dp0"
echo Test SPI1 en RAM. Sans charges. ST-Link 3.3V debranche.
choice /c ON /m "Lancer"
if errorlevel 2 exit /b
C:\test\xpack-openocd-0.12.0-7\bin\openocd.exe -f interface/stlink.cfg -c "transport select swd" -f target/numicro.cfg -c "adapter speed 100" -f test.tcl >resultat.txt 2>&1
type resultat.txt
echo Couper le 12 V.
pause
