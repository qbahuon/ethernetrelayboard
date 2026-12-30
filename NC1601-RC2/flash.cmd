@echo off
setlocal
cd /d "%~dp0"
set "OCD=C:\test\xpack-openocd-0.12.0-7\bin\openocd.exe"
set OPT=-f interface/stlink.cfg -c "transport select swd" -f target/numicro.cfg -c "adapter speed 100"
choice /c ON /m "Flasher NC1601 RC2 (sans charges, 3.3V ST-Link debranche)"
if errorlevel 2 exit /b
"%OCD%" %OPT% -c "program nc1601.bin 0x00000000 verify reset exit" > resultat.txt 2>&1
if errorlevel 1 goto failed
findstr /c:"Verified OK" resultat.txt >nul || goto failed
echo Flash verifie. Attente du lien Ethernet...
timeout /t 6 /nobreak >nul
ping.exe -4 -n 4 -w 1500 192.168.1.150 >> resultat.txt 2>&1
curl.exe --noproxy "*" -fsS --max-time 10 http://192.168.1.150/api/status -o status.json 2>>resultat.txt
if errorlevel 1 goto webfail
type status.json >>resultat.txt
echo.>>resultat.txt
findstr /c:"1.0-rc2" status.json >nul || goto webfail
echo API RC2 OK >>resultat.txt
curl.exe --noproxy "*" --compressed -fsS --max-time 20 http://192.168.1.150/ -o page.html 2>>resultat.txt
if errorlevel 1 goto webfail
findstr /c:"NC1601" page.html >nul || goto webfail
echo PAGE WEB OK - http://192.168.1.150/ >>resultat.txt
goto done
:webfail
echo HTTP non confirme. Verifier IP, port et authentification si deja configures. >>resultat.txt
goto done
:failed
echo Flash non confirme. Test interrompu. >>resultat.txt
:done
type resultat.txt
pause
