#requires -RunAsAdministrator
$ErrorActionPreference = 'Stop'
$root = 'HKLM:\SOFTWARE\HWID'
$cls  = 'HKLM:\SYSTEM\CurrentControlSet\Control\Class\{4d36e967-e325-11ce-bfc1-08002be10318}'
$net  = 'HKLM:\SYSTEM\CurrentControlSet\Control\Class\{4d36e972-e325-11ce-bfc1-08002be10318}'

$b = (Get-ItemProperty "$root\Backup").Json | ConvertFrom-Json
if (-not $b) { throw 'no backup' }

$cur = @((Get-ItemProperty $cls -EA SilentlyContinue).UpperFilters) | Where-Object { $_ -and $_ -ne 'hwspoofstor' }
Set-ItemProperty $cls UpperFilters ([string[]]$cur)

foreach ($d in @('hwspoofstor','hwspoofvol')) {
    Remove-Item "HKLM:\SYSTEM\CurrentControlSet\Services\$d" -Recurse -Force -EA SilentlyContinue
}
Remove-Item "$env:SystemRoot\System32\drivers\hwspoofstor.sys" -Force -EA SilentlyContinue
Remove-Item "$env:SystemRoot\System32\drivers\hwspoofvol.sys" -Force -EA SilentlyContinue

Set-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Cryptography' MachineGuid $b.MachineGuid
Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\IDConfigDB\Hardware Profiles\Current' HwProfileGuid $b.HwProfileGuid
Set-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion' ProductId $b.ProductId
Set-ItemProperty 'HKLM:\HARDWARE\DESCRIPTION\System\CentralProcessor\0' ProcessorNameString $b.CpuName

foreach ($m in $b.Macs) {
    Get-ChildItem $net | ForEach-Object {
        $p = Get-ItemProperty $_.PSPath
        if ($p.NetCfgInstanceId -eq $m.Id) {
            Remove-ItemProperty $_.PSPath NetworkAddress -EA SilentlyContinue
        }
    }
}

Remove-Item $root -Recurse -Force -EA SilentlyContinue
Write-Host "restored. original name was $($b.ComputerName) - rename manually if needed, then reboot." -ForegroundColor Green