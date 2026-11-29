#requires -Version 7.0
<#
.SYNOPSIS
    检查 J-Link 在 Windows 上是否已绑定到 WinUSB（OpenOCD 走 libusb 的充要条件）。

.DESCRIPTION
    OpenOCD 的 jlink 驱动经 libusb 访问探针，只认 WinUSB / libusbK / libusb0 这类用户态驱动；
    SEGGER 官方驱动（SEGGER / JLinkCDC / usbser）会独占设备，OpenOCD 必定报
    "Error: No J-Link device found"。本脚本列出当前接入的 J-Link 及其绑定的驱动服务，
    给出结论；加 -Test 时再实际跑一次 OpenOCD init 验证。

.EXAMPLE
    pwsh -File check_jlink_binding.ps1
    pwsh -File check_jlink_binding.ps1 -Test
#>
[CmdletBinding()]
param(
    [switch]$Test
)

$ErrorActionPreference = 'Stop'

$ocdRoot  = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path   # flash/openocd/win_x86_64
$ocdExe   = Join-Path $ocdRoot 'bin\openocd.exe'
$ocdScripts = Join-Path $ocdRoot 'scripts'

Write-Host "== J-Link 设备（Windows PnP，VID_1366） =="
$devs = @(Get-PnpDevice -PresentOnly -ErrorAction SilentlyContinue |
    Where-Object { $_.InstanceId -like 'USB\VID_1366*' })

if ($devs.Count -eq 0) {
    Write-Host "未检测到 J-Link。请插上探针后重试；若探针已被 Zadig 换成 WinUSB，仍会出现在这里。"
    exit 1
}

$rows = foreach ($d in $devs) {
    $svc = ''
    $drv = ''
    try { $svc = (Get-PnpDeviceProperty -InstanceId $d.InstanceId -KeyName 'DEVPKEY_Device_Service' -ErrorAction Stop).Data } catch {}
    try { $drv = (Get-PnpDeviceProperty -InstanceId $d.InstanceId -KeyName 'DEVPKEY_Device_DriverDesc' -ErrorAction Stop).Data } catch {}
    [PSCustomObject]@{
        设备     = $d.FriendlyName
        状态     = $d.Status
        驱动服务 = $svc
        驱动描述 = $drv
        实例ID   = $d.InstanceId
    }
}
$rows | Format-Table -AutoSize | Out-String -Width 200 | Write-Host

$winusbSet = @('WINUSB', 'WinUSB', 'libusbK', 'libusb0', 'LIBUSBK', 'LIBUSB0')
$bound = @($rows | Where-Object { $winusbSet -contains $_.驱动服务 })
if ($bound.Count -gt 0) {
    Write-Host "[判定] 已绑定用户态驱动（$($bound[0].驱动服务)），OpenOCD 可以直接认到探针。"
} else {
    Write-Host "[判定] 仍绑定在 SEGGER/串口驱动，OpenOCD 认不到。"
    Write-Host "       修复：用 Zadig（Options -> List All Devices）选中 J-Link，右侧驱动改为 WinUSB 后 Replace Driver。"
    Write-Host "       回滚：设备管理器里卸载该设备并勾选“删除驱动程序”，重插后由 SEGGER 安装包恢复。"
}

if ($Test) {
    if (-not (Test-Path -LiteralPath $ocdExe)) {
        Write-Host "[测试] 找不到 $ocdExe，先执行 python flash/flash.py install-openocd"
        exit 2
    }
    Write-Host "== OpenOCD init 实测（interface/jlink_swd.cfg + target/stm32f4x.cfg） =="
    & $ocdExe -s $ocdScripts -f interface/jlink_swd.cfg -f target/stm32f4x.cfg -c 'init; shutdown' 2>&1 |
        Select-String -Pattern 'transport|Info :|Error|Warn' |
        ForEach-Object { $_.Line.Trim() }
    Write-Host "[测试] 看到 “Info : ... SWD” 且无 “No J-Link device found” 即通过；其余报错按上文修复。"
}
