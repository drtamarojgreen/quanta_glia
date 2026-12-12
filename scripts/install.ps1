# ==============================================================================
# QuantaGlia Installer Wrapper (Windows PowerShell)
#
# Delegates to the repository's root install.ps1 when run from a local checkout,
# or downloads and runs it when invoked standalone.
#
# Usage:
#   powershell -ExecutionPolicy Bypass -File scripts/install.ps1 [OPTIONS]
# ==============================================================================

[CmdletBinding()]
param(
    [string]$BinDir = "",
    [string]$Prefix = "",
    [string]$GliaHome = "",
    [string]$SourceDir = "",
    [string]$RepoUrl = "",
    [string]$Ref = "",
    [switch]$WithTests,
    [switch]$NoPath,
    [switch]$Uninstall,
    [switch]$Help
)

$ErrorActionPreference = "Stop"

$InstallerUrl = if (-not [string]::IsNullOrWhiteSpace($env:GLIA_INSTALLER_URL)) {
    $env:GLIA_INSTALLER_URL
} else {
    "https://raw.githubusercontent.com/drtamarojgreen/quanta_glia/main/install.ps1"
}

if (-not [string]::IsNullOrWhiteSpace($PSScriptRoot)) {
    $rootInstaller = Join-Path (Split-Path -Parent $PSScriptRoot) "install.ps1"
    if (Test-Path $rootInstaller) {
        & $rootInstaller @PSBoundParameters
        return
    }
}

$tmpScript = Join-Path ([System.IO.Path]::GetTempPath()) ("quanta_glia-install-" + [System.Guid]::NewGuid().ToString("N") + ".ps1")
try {
    Invoke-RestMethod -Uri $InstallerUrl -OutFile $tmpScript
    & $tmpScript @PSBoundParameters
} finally {
    if (Test-Path $tmpScript) {
        Remove-Item -Path $tmpScript -Force -ErrorAction SilentlyContinue
    }
}
