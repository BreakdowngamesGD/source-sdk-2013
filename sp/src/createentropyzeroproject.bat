@echo off
devtools\bin\vpc.exe /f /hl2 /episodic /ez1 /ez2 /build_gamepadui /v +everything /mksln everything_entropyzero.sln
devtools\bin\vpc.exe /f /ez1 /v +game /mksln entropyzero.sln
devtools\bin\vpc.exe /f /ez2 /build_gamepadui /v +game +gamepadui /mksln entropyzero2.sln
if errorlevel 1 (
    echo VPC failed! Check build_fail.log for details.
    notepad build_fail.log
)
pause