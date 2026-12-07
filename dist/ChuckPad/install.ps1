# ChuckPad 夹持位 - 一键安装（PowerShell）
# 用法：右键「以 PowerShell 运行」，或双击 install.bat

$ErrorActionPreference = 'Continue'
$Host.UI.RawUI.WindowTitle = 'ChuckPad 夹持位 - 安装'

function Line { Write-Host ('-' * 60) -ForegroundColor DarkGray }

Line
Write-Host '  ChuckPad 夹持位 - 一键安装' -ForegroundColor Cyan
Line
Write-Host ''

# ---------- 1. 定位源目录 ----------
$srcRoot = $PSScriptRoot
if (-not (Test-Path "$srcRoot\startup\ChuckPad.dll")) {
  Write-Host '[错误] 找不到 startup\ChuckPad.dll' -ForegroundColor Red
  Write-Host '       请把本脚本放在解压后的 ChuckPad 文件夹里运行。'
  Read-Host '按回车退出'; exit 1
}
Write-Host "[1/5] 源目录: $srcRoot" -ForegroundColor Green

# ---------- 2. 选择安装目录 ----------
Write-Host ''
Write-Host '安装到哪个目录？' -ForegroundColor Yellow
Write-Host '  直接回车 = D:\NXUSER' -ForegroundColor DarkGray
$dest = Read-Host '安装路径'
if ([string]::IsNullOrWhiteSpace($dest)) { $dest = 'D:\NXUSER' }
$dest = $dest.TrimEnd('\')

if (-not (Test-Path $dest)) {
  New-Item -ItemType Directory -Force -Path $dest | Out-Null
}
Write-Host "[2/5] 安装目录: $dest" -ForegroundColor Green

# ---------- 3. 复制文件 ----------
foreach ($sub in @('startup','application')) {
  $target = Join-Path $dest $sub
  if (-not (Test-Path $target)) { New-Item -ItemType Directory -Force -Path $target | Out-Null }
  Copy-Item "$srcRoot\$sub\*" $target -Recurse -Force
}
Copy-Item "$srcRoot\README.md" $dest -Force -ErrorAction SilentlyContinue
Write-Host '[3/5] 文件已复制' -ForegroundColor Green

# ---------- 4. 找 NX 并注册 ----------
Write-Host ''
Write-Host '[4/5] 查找 NX 安装目录...' -ForegroundColor Green

$nxCandidates = @()

# 4.1 环境变量
if ($env:UGII_BASE_DIR) {
  if (Test-Path "$env:UGII_BASE_DIR\UGII\menus\custom_dirs.dat") {
    $nxCandidates += $env:UGII_BASE_DIR
  }
}

# 4.2 注册表
foreach ($key in @(
  'HKLM:\SOFTWARE\Siemens\NX',
  'HKLM:\SOFTWARE\WOW6432Node\Siemens\NX'
)) {
  if (Test-Path $key) {
    Get-ChildItem $key -ErrorAction SilentlyContinue | ForEach-Object {
      $p = (Get-ItemProperty $_.PSPath -ErrorAction SilentlyContinue).UGII_BASE_DIR
      if ($p -and (Test-Path "$p\UGII\menus\custom_dirs.dat")) { $nxCandidates += $p }
    }
  }
}

# 4.3 扫描常见盘符
foreach ($drive in @('C:','D:','E:','F:')) {
  if (-not (Test-Path "$drive\")) { continue }
  Get-ChildItem $drive -Directory -ErrorAction SilentlyContinue |
    Where-Object { $_.Name -match '^(ug|nx|siemens|rj)' } |
    ForEach-Object {
      Get-ChildItem $_.FullName -Directory -ErrorAction SilentlyContinue |
        ForEach-Object {
          if (Test-Path "$($_.FullName)\UGII\menus\custom_dirs.dat") { $nxCandidates += $_.FullName }
        }
      if (Test-Path "$($_.FullName)\UGII\menus\custom_dirs.dat") { $nxCandidates += $_.FullName }
    }
}

$nxCandidates = $nxCandidates | Select-Object -Unique | Where-Object { $_ -ne $dest }

if ($nxCandidates.Count -gt 0) {
  Write-Host "  找到 $($nxCandidates.Count) 个 NX：" -ForegroundColor Green
  $nxCandidates | ForEach-Object { Write-Host "    $_" -ForegroundColor DarkGray }
}

if ($nxCandidates.Count -eq 0) {
  Write-Host ''
  Write-Host '  没自动找到 NX。' -ForegroundColor Yellow
  Write-Host '  手动输入 NX 安装目录（含 UGII 文件夹的那层，例如 D:\rj\ug2312）' -ForegroundColor DarkGray
  $manual = Read-Host '  NX 目录'
  if ($manual -and (Test-Path "$manual\UGII\menus\custom_dirs.dat")) {
    $nxCandidates = @($manual)
  }
}

if ($nxCandidates.Count -eq 0) {
  Write-Host '[警告] 没找到 custom_dirs.dat，跳过自动注册。' -ForegroundColor Red
  Write-Host ''
  Write-Host '请手动注册：' -ForegroundColor Yellow
  Write-Host "  编辑 <NX安装目录>\UGII\menus\custom_dirs.dat"
  Write-Host "  末尾加一行： $dest"
  Read-Host '按回车退出'; exit 0
}

# 4.4 注册到每个找到的 NX
foreach ($nx in $nxCandidates) {
  $cd = "$nx\UGII\menus\custom_dirs.dat"
  Write-Host "  NX: $nx"

  # 去只读
  try {
    $f = Get-Item $cd
    if ($f.IsReadOnly) { Set-ItemProperty -Path $cd -Name IsReadOnly -Value $false -ErrorAction Stop }
  } catch {
    Write-Host "    [跳过] 无写权限，请手动注册" -ForegroundColor Yellow
    continue
  }

  # 备份一次
  $bak = "$cd.chuckpad.bak"
  if (-not (Test-Path $bak)) { Copy-Item $cd $bak -Force -ErrorAction SilentlyContinue }

  # 检查是否已注册
  $content = [System.IO.File]::ReadAllText($cd, [System.Text.Encoding]::UTF8)
  if ($content -match [regex]::Escape($dest)) {
    Write-Host "    已注册，跳过" -ForegroundColor DarkGray
  } else {
    $new = $content.TrimEnd() + "`r`n" + $dest + "`r`n"
    try {
      [System.IO.File]::WriteAllText($cd, $new, (New-Object System.Text.UTF8Encoding($false)))
      Write-Host "    已注册: $dest" -ForegroundColor Green
    } catch {
      Write-Host "    [失败] $($_.Exception.Message)" -ForegroundColor Red
    }
  }
}

# ---------- 5. 完成 ----------
Write-Host ''
Line
Write-Host '  安装完成' -ForegroundColor Green
Line
Write-Host ''
Write-Host '下一步：' -ForegroundColor Yellow
Write-Host '  1. 如果 NX 正在运行，先完全关闭'
Write-Host '  2. 重新启动 NX'
Write-Host '  3. 菜单栏右侧会出现 NXUSER 标签页'
Write-Host '  4. 点 NXUSER → 夹持位'
Write-Host ''
Write-Host "参数配置文件位置: $dest\application\ChuckPad.cfg" -ForegroundColor DarkGray
Write-Host '（首次使用后自动生成，可直接用记事本编辑）' -ForegroundColor DarkGray
Write-Host ''
Read-Host '按回车退出'
