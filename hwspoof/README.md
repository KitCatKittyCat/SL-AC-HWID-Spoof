1\. build.cmd

2\. setup.cmd, reboot

3\. svcProbe.ps1          - snapshot BEFORE

4\. svcInstall.ps1        - as admin

5\. reboot

6\. svcProbe.ps1          - compare

7\. play

...

revert svcRestore.ps1, reboot

panic  WinRE - reg load - delete hwspoofstor from UpperFilters

