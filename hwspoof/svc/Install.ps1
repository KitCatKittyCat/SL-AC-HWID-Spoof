#requires -RunAsAdministrator
$ErrorActionPreference = 'Stop'
$root = 'HKLM:\SOFTWARE\HWID'
$svc  = 'HKLM:\SYSTEM\CurrentControlSet\Services\hwspoof'
$drv  = "$env:SystemRoot\System32\drivers"
$cls  = 'HKLM:\SYSTEM\CurrentControlSet\Control\Class\{4d36e967-e325-11ce-bfc1-08002be10318}'

Add-Type -Path (Join-Path $PSScriptRoot 'derive.cs')
$null = [Derive]::Init($args -contains '-Reroll')

if (-not (Test-Path "$root\Backup")) {
    $orig = [ordered]@{
        MachineGuid   = (Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Cryptography').MachineGuid
        HwProfileGuid = (Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\IDConfigDB\Hardware Profiles\Current').HwProfileGuid
        ProductId     = (Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion').ProductId
        CpuName       = (Get-ItemProperty 'HKLM:\HARDWARE\DESCRIPTION\System\CentralProcessor\0').ProcessorNameString
        ComputerName  = $env:COMPUTERNAME
        Macs          = @(Get-NetAdapter | ForEach-Object { [ordered]@{ Id = $_.InterfaceGuid; Orig = $_.MacAddress } })
    }
    New-Item "$root\Backup" -Force | Out-Null
    Set-ItemProperty "$root\Backup" -Name Json -Value ($orig | ConvertTo-Json -Depth 5)
}

Set-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Cryptography' MachineGuid ([Derive]::Uuid('mg'))
Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\IDConfigDB\Hardware Profiles\Current' HwProfileGuid ([Derive]::Uuid('hw'))
Set-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion' ProductId ([Derive]::ProductId())
Set-ItemProperty 'HKLM:\HARDWARE\DESCRIPTION\System\CentralProcessor\0' ProcessorNameString ([Derive]::CpuName())

$net = 'HKLM:\SYSTEM\CurrentControlSet\Control\Class\{4d36e972-e325-11ce-bfc1-08002be10318}'
Get-ChildItem $net | ForEach-Object {
    $p = Get-ItemProperty $_.PSPath
    if ($p.NetCfgInstanceId) { Set-ItemProperty $_.PSPath NetworkAddress ([Derive]::Mac($p.NetCfgInstanceId)) }
}

if (-not (Get-LocalUser scpsl1 -EA SilentlyContinue)) { New-LocalUser scpsl1 -NoPassword | Out-Null }

Remove-Item "$env:APPDATA\SCP Secret Laboratory\*" -Recurse -Force -EA SilentlyContinue
Remove-Item "$env:LOCALAPPDATA\..\LocalLow\Northwood\SCP Secret Laboratory\*" -Recurse -Force -EA SilentlyContinue

New-Item $svc -Force | Out-Null
Set-ItemProperty $svc Seed ([Derive]::Init($false)) -Type QWord

Copy-Item (Join-Path $PSScriptRoot '..\build\*.sys') $drv -Force

foreach ($d in @('hwspoofstor','hwspoofvol')) {
    $k = "HKLM:\SYSTEM\CurrentControlSet\Services\$d"
    New-Item $k -Force | Out-Null
    Set-ItemProperty $k Type 1 -Type DWord
    Set-ItemProperty $k Start 0 -Type DWord
    Set-ItemProperty $k ErrorControl 1 -Type DWord
    Set-ItemProperty $k ImagePath "$drv\$d.sys" -Type ExpandString
}
Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\hwspoofvol' Type 2 -Type DWord
Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\hwspoofvol' Group 'FSFilter Activity Monitor'
New-Item 'HKLM:\SYSTEM\CurrentControlSet\Services\hwspoofvol\Instances\hwspoofvol' -Force | Out-Null
Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\hwspoofvol\Instances' DefaultInstance 'hwspoofvol'
Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\hwspoofvol\Instances\hwspoofvol' Altitude '370030'
Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\hwspoofvol\Instances\hwspoofvol' Flags 0 -Type DWord

$cur = @((Get-ItemProperty $cls -EA SilentlyContinue).UpperFilters) | Where-Object { $_ -and $_ -ne 'hwspoofstor' }
Set-ItemProperty $cls UpperFilters ([string[]](@($cur) + 'hwspoofstor'))

Write-Host 'installed. reboot to apply.' -ForegroundColor Green