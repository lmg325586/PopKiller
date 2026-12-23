# New-Setup.ps1 — 从已构建的 Release 输出生成 PopKiller 安装包（Inno Setup / 机器级 / 中文界面）
#
# 前置：
#   1) 已构建：x64\Release\winui 中的 winui.exe 与 PopKiller.Update.exe；
#   2) 已安装 Inno Setup 6.5+（含 ISCC.exe），并确保 installer\lang\ChineseSimplified.isl 存在。
#
# 用法（在仓库根或任意位置）：
#   pwsh -File installer\New-Setup.ps1
#   pwsh -File installer\New-Setup.ps1 -Version 0.12 -SetupName PopKiller-Beta0.12-x64-setup
#
# 说明：脚本把 VC++ 运行时（app-local）与打包所需文件放进临时舞台，排除 pdb/lib/exp 与运行期文件，
#       再调用 ISCC 编译 installer\PopKiller.iss。产物默认输出到 dist\。

[CmdletBinding()]
param(
  [string]$AppOutput,                                   # 默认 <repo>\x64\Release\winui
  [string]$OutputDir,                                   # 默认 <repo>\dist
  [string]$Version = "0.12",
  [string]$SetupName,                                   # 不含扩展名的输出文件名
  [string]$Iscc                                         # 可选：显式指定 ISCC.exe 路径
)

$ErrorActionPreference = "Stop"
if ($PSVersionTable.PSEdition -ne 'Core' -or $PSVersionTable.PSVersion.Major -lt 7) {
    throw "This script requires PowerShell 7 (pwsh). Run it with: pwsh -File `"$PSCommandPath`""
}

$root = Split-Path -Parent $PSScriptRoot
if (-not $AppOutput) { $AppOutput = Join-Path $root "x64\Release\winui" }
if (-not $OutputDir) { $OutputDir = Join-Path $root "dist" }
if (-not $SetupName) { $SetupName = "PopKiller-Beta$Version-x64-setup" }
$issPath = Join-Path $PSScriptRoot "PopKiller.iss"
$outExe = Join-Path $OutputDir "$SetupName.exe"

if (-not (Test-Path (Join-Path $AppOutput "winui.exe"))) {
    throw "找不到 $AppOutput\winui.exe，请先构建 Release|x64。"
}
if (-not (Test-Path (Join-Path $AppOutput "PopKiller.Update.exe"))) {
    throw "找不到 $AppOutput\PopKiller.Update.exe，请先构建 Release|x64（installer\PopKiller.Update.vcxproj）。"
}
if (-not (Test-Path (Join-Path $PSScriptRoot "lang\ChineseSimplified.isl"))) {
    throw "缺少 installer\lang\ChineseSimplified.isl（简体中文语言文件）"
}

# ISCC（Inno Setup 编译器，支持 6.x / 7.x）
if (-not $Iscc) {
    $candidates = @()
    foreach ($base in @(${env:ProgramFiles(x86)}, $env:ProgramFiles, (Join-Path $env:LOCALAPPDATA "Programs"))) {
        if ($base -and (Test-Path $base)) {
            $candidates += Get-ChildItem $base -Directory -Filter "Inno Setup*" -ErrorAction SilentlyContinue |
                Sort-Object Name -Descending |
                ForEach-Object { Join-Path $_.FullName "ISCC.exe" } |
                Where-Object { Test-Path $_ }
        }
    }
    $Iscc = $candidates | Select-Object -First 1
    if (-not $Iscc) { $Iscc = (Get-Command iscc.exe -ErrorAction SilentlyContinue).Source }
}
if (-not $Iscc -or -not (Test-Path $Iscc)) {
    throw "未找到 ISCC.exe，请先安装 Inno Setup 6.5+（https://jrsoftware.org/isdl.php）"
}

# 舞台（临时目录，避免污染构建输出）
$stagingRoot = Join-Path ([System.IO.Path]::GetTempPath()) ("popkiller_setup_" + [guid]::NewGuid().ToString("N"))
$stage = Join-Path $stagingRoot "PopKiller"
$pendingExe = $null
New-Item -ItemType Directory -Force -Path $stage | Out-Null

try {
    Write-Host "复制输出到舞台：$stage"
    foreach ($item in Get-ChildItem -LiteralPath $AppOutput | Where-Object {
        $_.Name -notin @('logs', 'crashpad')
    }) {
        Copy-Item -LiteralPath $item.FullName -Destination $stage -Recurse -Force
    }

    $stageModels = Join-Path $stage "StaticML"
    if (-not (Test-Path $stageModels)) {
        Copy-Item -LiteralPath (Join-Path $root "StaticML") -Destination $stageModels -Recurse
    }

    Write-Host "排除 pdb/lib/exp 与运行期文件"
    Get-ChildItem $stage -Recurse -File | Where-Object { $_.Extension -in @('.pdb','.lib','.exp','.dmp') } | Remove-Item -Force
    Get-ChildItem $stage -Force -File |
        Where-Object { $_.Name -in @('rules.json','rules.json.bak','labels.json','winui.ini','blocklog.txt','notifydiag.txt') -or $_.Name -like 'rules.json.corrupt-*' -or $_.Extension -eq '.log' } |
        Remove-Item -Force

    Write-Host "只保留 zh-CN/en-US 语言资源"
    Get-ChildItem $stage -Directory |
        Where-Object { $_.Name -match '^[a-z]{2}(-[A-Za-z]+)*$' -and $_.Name -notin @('zh-CN','en-US') } |
        Remove-Item -Recurse -Force

    # VC++ 运行时（app-local）
    $redists = foreach ($base in @($env:ProgramW6432, $env:ProgramFiles, ${env:ProgramFiles(x86)}) |
        Where-Object { $_ } | Select-Object -Unique) {
        Get-ChildItem (Join-Path $base 'Microsoft Visual Studio/*/*/VC/Redist/MSVC') -Directory -ErrorAction SilentlyContinue
    }
    $crt = $redists | ForEach-Object {
        Get-ChildItem $_.FullName -Directory -ErrorAction SilentlyContinue
    } | Sort-Object Name -Descending | ForEach-Object {
        Get-ChildItem (Join-Path $_.FullName 'x64/Microsoft.VC*.CRT') -Directory -ErrorAction SilentlyContinue
    } | Select-Object -First 1
    if ($crt) {
        Copy-Item (Join-Path $crt.FullName '*.dll') $stage -Force
        Write-Host "已加入 VC++ 运行时：$($crt.FullName)"
    } else {
        Write-Warning "未找到 x64 VC++ CRT，目标机需自备 VC++ 运行库"
    }

    # 先在临时目录产出，成功后再替换 dist 里的同名安装包
    $stageOutput = Join-Path $stagingRoot "Output"
    New-Item -ItemType Directory -Force -Path $stageOutput | Out-Null
    $stageExe = Join-Path $stageOutput "$SetupName.exe"

    Write-Host "编译安装包：$outExe"
    & $Iscc "/DStageDir=$stage" "/DAppVer=$Version" "/DOutDir=$stageOutput" "/DSetupName=$SetupName" $issPath
    if ($LASTEXITCODE -ne 0) { throw "ISCC 编译失败（exit $LASTEXITCODE）" }
    if (-not (Test-Path $stageExe) -or (Get-Item $stageExe).Length -eq 0) { throw "未生成有效的安装包：$outExe" }

    New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null
    $pendingExe = Join-Path $OutputDir ("popkiller_setup_" + [guid]::NewGuid().ToString("N") + ".tmp")
    Copy-Item -LiteralPath $stageExe -Destination $pendingExe
    [IO.File]::Move($pendingExe, $outExe, $true)

    $files = (Get-ChildItem $stage -Recurse -File | Measure-Object).Count
    $f = Get-Item $outExe
    Write-Host ("完成：{0}  ({1:N2} MB, {2} 个文件)" -f $f.Name, ($f.Length / 1MB), $files)
    Write-Output $outExe
}
finally {
    if ($pendingExe) { Remove-Item -LiteralPath $pendingExe -ErrorAction SilentlyContinue }
    Remove-Item -Recurse -Force $stagingRoot -ErrorAction SilentlyContinue
}
