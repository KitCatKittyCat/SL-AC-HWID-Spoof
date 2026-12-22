@echo off
bcdedit /set testsigning on
bcdedit /set nointegritychecks on
echo reboot, then run svc\Install.ps1 as admin