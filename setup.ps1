[CmdletBinding()]
param(
    [switch]$NoPath,
    [switch]$Help
)

$ErrorActionPreference = "Stop"

function Show-Usage {
    @"
Set up QuantaGlia's Windows build tools.

Usage:
  powershell -ExecutionPolicy Bypass -File .\setup.ps1
  pwsh .\setup.ps1

Installs CMake and Git with winget, then installs MSYS2 UCRT64 g++ and GNU Make.
The tool directories are added to your user PATH.

Options:
  -NoPath  Install the tools without changing the user PATH
  -Help    Show this help
"@ | Write-Host
}

function Add-UserPathEntry {
    param([Parameter(Mandatory)][string]$Directory)

    $normalized = [IO.Path]::GetFullPath($Directory).TrimEnd('\', '/')
    $userPath = [Environment]::GetEnvironmentVariable('Path', 'User')
    $entries = @($userPath -split ';' | Where-Object { -not [string]::IsNullOrWhiteSpace($_) })
    $found = $false
    foreach ($entry in $entries) {
        try {
            if ([IO.Path]::GetFullPath($entry.Trim()).TrimEnd('\', '/') -ieq $normalized) {
                $found = $true
                break
            }
        } catch {
            # Ignore malformed or unresolved existing PATH entries.
        }
    }

    if (-not $found) {
        [Environment]::SetEnvironmentVariable('Path', (@($entries) + $normalized) -join ';', 'User')
        Write-Host "Added to user PATH: $normalized" -ForegroundColor Green
    }
    if (($env:Path -split ';') -notcontains $normalized) {
        $env:Path = "$normalized;$env:Path"
    }
}

function Install-WingetPackage {
    param(
        [Parameter(Mandatory)][string]$Id,
        [Parameter(Mandatory)][string]$Command
    )

    if (Get-Command $Command -ErrorAction SilentlyContinue) {
        Write-Host "$Command is already available." -ForegroundColor Green
        return
    }

    Write-Host "Installing $Id..." -ForegroundColor Cyan
    & winget install --id $Id --exact --source winget --silent --accept-package-agreements --accept-source-agreements
    if ($LASTEXITCODE -ne 0) {
        throw "winget failed to install $Id (exit code $LASTEXITCODE)."
    }
}

if ($Help) {
    Show-Usage
    return
}

if (-not (Get-Command winget -ErrorAction SilentlyContinue)) {
    throw 'winget is required. Install "App Installer" from the Microsoft Store, then rerun setup.ps1.'
}

Install-WingetPackage -Id 'Kitware.CMake' -Command 'cmake'
Install-WingetPackage -Id 'Git.Git' -Command 'git'

# The MSYS2 installer uses C:\msys64 by default; MSYS2_ROOT supports custom locations.
$msysRoots = @()
if (-not [string]::IsNullOrWhiteSpace($env:MSYS2_ROOT)) { $msysRoots += $env:MSYS2_ROOT }
$msysRoots += 'C:\msys64'
$msysRoot = $msysRoots | Where-Object { Test-Path (Join-Path $_ 'usr\bin\bash.exe') } | Select-Object -First 1

if (-not $msysRoot) {
    Write-Host 'Installing MSYS2...' -ForegroundColor Cyan
    & winget install --id MSYS2.MSYS2 --exact --source winget --silent --accept-package-agreements --accept-source-agreements
    if ($LASTEXITCODE -ne 0) {
        throw "winget failed to install MSYS2 (exit code $LASTEXITCODE)."
    }
    $msysRoot = $msysRoots | Where-Object { Test-Path (Join-Path $_ 'usr\bin\bash.exe') } | Select-Object -First 1
}

if (-not $msysRoot) {
    throw 'MSYS2 was not found after installation. Set MSYS2_ROOT to its installation directory and rerun setup.ps1.'
}

$bash = Join-Path $msysRoot 'usr\bin\bash.exe'
Write-Host 'Installing MinGW-w64 g++ and GNU Make through MSYS2...' -ForegroundColor Cyan
& $bash -lc 'pacman -S --needed --noconfirm mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-make make'
if ($LASTEXITCODE -ne 0) {
    throw "MSYS2 pacman failed to install the C++ toolchain (exit code $LASTEXITCODE)."
}

if (-not $NoPath) {
    Add-UserPathEntry -Directory (Join-Path $msysRoot 'ucrt64\bin')
    Add-UserPathEntry -Directory (Join-Path $msysRoot 'usr\bin')
}

# Reload PATH entries added by winget so this script can verify them immediately.
$machinePath = [Environment]::GetEnvironmentVariable('Path', 'Machine')
$userPath = [Environment]::GetEnvironmentVariable('Path', 'User')
$env:Path = "$machinePath;$userPath;$env:Path"

foreach ($command in @('cmake', 'ctest', 'git', 'g++', 'c++', 'make', 'mingw32-make')) {
    $tool = Get-Command $command -ErrorAction SilentlyContinue
    if (-not $tool) {
        throw "'$command' was not found. Open a new terminal or add its installation directory to PATH."
    }
    Write-Host "[ok] $command -> $($tool.Source)" -ForegroundColor Green
}

Write-Host "`nBuild tools are ready. Open a new terminal to use the persisted PATH." -ForegroundColor Green
