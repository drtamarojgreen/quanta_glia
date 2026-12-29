# ==============================================================================
# QuantaGlia Standalone Installer (Cross-Platform PowerShell: Windows, Linux, macOS)
#
# Installs the `glia` / `glia.exe` binary and its rules.xml from any directory,
# either from an existing local checkout or by automatically cloning QuantaGlia.
#
# Quick install from anywhere (Windows PowerShell / pwsh):
#   irm https://raw.githubusercontent.com/drtamarojgreen/quanta_glia/main/install.ps1 | iex
#
# Local install from any working directory:
#   powershell -ExecutionPolicy Bypass -File C:\path\to\quanta_glia\install.ps1
#   pwsh /path/to/quanta_glia/install.ps1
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
    [switch]$WithTissdb,
    [string]$TissdbSource = "",
    [string]$TissdbPort = "",
    [string]$TissdbRepository = "",
    [switch]$Help
)

& {
$ErrorActionPreference = "Stop"

$DefaultRepoUrl = "https://github.com/drtamarojgreen/quanta_glia.git"
$DefaultTissdbUrl = "https://github.com/drtamarojgreen/quanta_tissu.git"
$IsWindowsHost = ($env:OS -eq "Windows_NT") -or ($PSVersionTable.Platform -eq "Win32NT") -or (-not $PSVersionTable.Platform)
$BinName = if ($IsWindowsHost) { "glia.exe" } else { "glia" }
# What the Sips and VisionLint panels run. They are built with glia and installed beside it.
$CompanionNames = if ($IsWindowsHost) { @("sorrel.exe", "visionlint.exe") } else { @("sorrel", "visionlint") }
$DefaultBinSubpath = if ($IsWindowsHost) { ".glia\bin" } else { ".local/bin" }

function Show-Usage {
    @"
QuantaGlia (glia) Cross-Platform PowerShell Installer

Usage:
  irm https://raw.githubusercontent.com/drtamarojgreen/quanta_glia/main/install.ps1 | iex
  powershell -ExecutionPolicy Bypass -File install.ps1 [OPTIONS]
  pwsh install.ps1 [OPTIONS]

Options:
  -BinDir DIR       Directory to install $BinName (default: `$HOME/$DefaultBinSubpath)
  -Prefix DIR       Install prefix; sets BinDir to DIR/bin
  -GliaHome DIR     Directory for glia rules.xml and workflow data (default: `$env:GLIA_HOME or `$HOME/.glia)
  -SourceDir DIR    Build from a specific local quanta_glia checkout
  -RepoUrl URL      Git repository URL to clone (default: $DefaultRepoUrl)
  -Ref REF          Git branch, tag, or commit SHA to install
  -WithTests        Build and run sorrel_test verification suite before installing
  -NoPath           Do not modify PATH
  -Uninstall        Remove $BinName, sorrel and visionlint from BinDir (with the TissDB plugin on,
                    its database is exported into the data directory first)
  -WithTissdb       Install TissDB before glia, and turn the TissDB plugin on
  -TissdbSource DIR       A quanta_tissu checkout to build TissDB from (default: clone
                          $DefaultTissdbUrl into GliaHome/tissdb/src)
  -TissdbPort N           The port for TissDB (default: 9876)
  -TissdbRepository DIR   The repository whose data directory goes into TissDB (default: the
                          glia checkout being installed, unless it is a temporary clone)
  -Help             Show this help message

Environment variables (useful with 'irm ... | iex'):
  GLIA_BIN_DIR, GLIA_HOME, GLIA_SOURCE_DIR, GLIA_REPO_URL, GLIA_REF,
  GLIA_WITH_TESTS=1, GLIA_NO_PATH=1, GLIA_WITH_TISSDB=1, GLIA_TISSDB_SOURCE,
  GLIA_TISSDB_PORT, GLIA_TISSDB_REPOSITORY
"@ | Write-Host
}

function Expand-HomePath {
    param([string]$PathValue)
    if ([string]::IsNullOrWhiteSpace($PathValue)) {
        return $PathValue
    }
    if ($PathValue -eq "~") {
        return $HOME
    }
    if ($PathValue.StartsWith("~/") -or $PathValue.StartsWith("~\")) {
        return Join-Path $HOME $PathValue.Substring(2)
    }
    return $PathValue
}

function Test-QuantaGliaRepo {
    param([string]$CandidateDir)
    if ([string]::IsNullOrWhiteSpace($CandidateDir)) {
        return $false
    }
    return (Test-Path (Join-Path $CandidateDir "CMakeLists.txt")) -and
           (Test-Path (Join-Path $CandidateDir (Join-Path "src" (Join-Path "app" "glia_main.cpp")))) -and
           (Test-Path (Join-Path $CandidateDir (Join-Path "data" "rules.xml")))
}

function Invoke-GitClone {
    param(
        [string]$Url,
        [string]$GitRef,
        [string]$Destination
    )

    if (-not (Get-Command git -ErrorAction SilentlyContinue)) {
        throw "git is required to download QuantaGlia. Install git (e.g. 'winget install Git.Git') or pass -SourceDir <local-checkout>."
    }

    if (-not [string]::IsNullOrWhiteSpace($GitRef)) {
        Write-Host "Cloning $Url (ref: $GitRef)..." -ForegroundColor Cyan
        & git clone --depth 1 --branch $GitRef $Url $Destination 2>$null
        if ($LASTEXITCODE -eq 0) {
            return
        }

        if (Test-Path $Destination) {
            Remove-Item -Recurse -Force $Destination
        }
        New-Item -ItemType Directory -Path $Destination | Out-Null

        & git -C $Destination init -q
        if ($LASTEXITCODE -ne 0) { throw "Failed to initialize temporary git repository." }
        & git -C $Destination remote add origin $Url
        if ($LASTEXITCODE -ne 0) { throw "Failed to add git remote '$Url'." }

        & git -C $Destination fetch --depth 1 origin $GitRef 2>$null
        if ($LASTEXITCODE -eq 0) {
            & git -C $Destination checkout -q --detach FETCH_HEAD
            if ($LASTEXITCODE -eq 0) { return }
        }

        & git -C $Destination fetch origin
        if ($LASTEXITCODE -ne 0) { throw "Failed to fetch ref '$GitRef' from '$Url'." }
        & git -C $Destination checkout -q --detach $GitRef
        if ($LASTEXITCODE -ne 0) { throw "Failed to check out ref '$GitRef'." }
    } else {
        Write-Host "Cloning $Url..." -ForegroundColor Cyan
        & git clone --depth 1 $Url $Destination
        if ($LASTEXITCODE -ne 0) {
            throw "Failed to clone '$Url'."
        }
    }
}

function Install-RulesFile {
    param(
        [string]$RulesSource,
        [string]$TargetGliaHome
    )

    if (-not (Test-Path $TargetGliaHome)) {
        New-Item -ItemType Directory -Path $TargetGliaHome -Force | Out-Null
    }

    $RulesDest = Join-Path $TargetGliaHome "rules.xml"
    if (Test-Path $RulesDest) {
        $srcHash = (Get-FileHash -Path $RulesSource -Algorithm SHA256).Hash
        $dstHash = (Get-FileHash -Path $RulesDest -Algorithm SHA256).Hash
        if ($srcHash -eq $dstHash) {
            Write-Host "[ok] Rules already up to date at $RulesDest" -ForegroundColor Green
            return
        }
        Copy-Item -Path $RulesDest -Destination "$RulesDest.bak" -Force
        Copy-Item -Path $RulesSource -Destination $RulesDest -Force
        Write-Host "[ok] Updated $RulesDest (previous copy backed up to $RulesDest.bak)" -ForegroundColor Green
    } else {
        Copy-Item -Path $RulesSource -Destination $RulesDest -Force
        Write-Host "[ok] Installed rules to $RulesDest" -ForegroundColor Green
    }
}

function Test-CMakeUsingMinGW {
    param([string]$BuildDir)
    $cachePath = Join-Path $BuildDir "CMakeCache.txt"
    if (-not (Test-Path $cachePath)) {
        return $false
    }
    $content = Get-Content -Path $cachePath -Raw
    if ($content -match "CMAKE_CXX_COMPILER:FILEPATH=.*(g\+\+|c\+\+)(\.exe)?\r?\n") {
        if ($content -notmatch "CMAKE_GENERATOR:INTERNAL=Visual Studio") {
            return $true
        }
    }
    return $false
}

# Whether the Visual Studio C++ tools are installed, which CMake's default generator needs on Windows.
function Test-VisualStudio {
    if (Get-Command cl -ErrorAction SilentlyContinue) {
        return $true
    }
    $programs = ${env:ProgramFiles(x86)}
    if ([string]::IsNullOrWhiteSpace($programs)) {
        return $false
    }
    $vswhere = Join-Path $programs "Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) {
        return $false
    }
    $found = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null
    return -not [string]::IsNullOrWhiteSpace(($found | Out-String))
}

# The CMake generators to try, best first. "" is CMake's default. On Windows that is Visual Studio,
# or NMake, and without Visual Studio it fails with "CMAKE_CXX_COMPILER not set, after
# EnableLanguage", so it is tried first only where Visual Studio is installed.
function Get-CMakeGenerators {
    if (-not $IsWindowsHost) {
        return ,@("")
    }
    $generators = @()
    if (Test-VisualStudio) {
        $generators += ""
    }
    $gxx = Get-Command g++ -ErrorAction SilentlyContinue
    if ((Get-Command ninja -ErrorAction SilentlyContinue) -and ($gxx -or (Get-Command cl -ErrorAction SilentlyContinue))) {
        $generators += "Ninja"
    }
    if ((Get-Command mingw32-make -ErrorAction SilentlyContinue) -and $gxx) {
        $generators += "MinGW Makefiles"
    }
    if ((Get-Command make -ErrorAction SilentlyContinue) -and $gxx) {
        $generators += "Unix Makefiles"
    }
    if ($generators.Count -eq 0) {
        # Nothing found: CMake's own attempt says what is missing.
        $generators += ""
    }
    return ,$generators
}

# Configures with the first generator that works. What a generator that didn't work printed is
# shown only if none did, so a working build doesn't show errors.
function Invoke-CMakeConfigure {
    param(
        [string]$SourcePath,
        [string]$BuildPath
    )

    $prevPref = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        $failures = @()
        foreach ($gen in (Get-CMakeGenerators)) {
            $label = if ($gen) { "the '$gen' generator" } else { "CMake's default generator" }
            if (Test-Path $BuildPath) {
                Remove-Item -Recurse -Force $BuildPath
            }
            New-Item -ItemType Directory -Path $BuildPath -Force | Out-Null
            Write-Host "Configuring CMake with $label..." -ForegroundColor Cyan
            $cmakeArgs = @("-S", $SourcePath, "-B", $BuildPath, "-DCMAKE_BUILD_TYPE=Release")
            if ($gen) {
                $cmakeArgs = @("-G", $gen) + $cmakeArgs
            }
            $output = @(& cmake @cmakeArgs 2>&1 | ForEach-Object { "$_" })
            if ($LASTEXITCODE -eq 0) {
                $output | Out-Host
                Write-Host "[ok] Configured CMake with $label" -ForegroundColor Green
                return $true
            }
            Write-Host "  That generator can't be used here. Trying the next one." -ForegroundColor DarkGray
            $failures += "--- $label ---"
            $failures += $output
        }
        Write-Host "No CMake generator worked. What CMake said:" -ForegroundColor Red
        $failures | Out-Host
        return $false
    } finally {
        $ErrorActionPreference = $prevPref
    }
}

function Add-ToUserPath {
    param([string]$TargetBinDir)

    $sep = [System.IO.Path]::PathSeparator
    $trimChars = [char[]]@('\', '/')
    $normalizedTarget = $TargetBinDir.Trim().TrimEnd($trimChars)

    if ($IsWindowsHost) {
        $userPath = [Environment]::GetEnvironmentVariable("Path", "User")
        $existingEntries = @()
        if (-not [string]::IsNullOrWhiteSpace($userPath)) {
            $existingEntries = $userPath -split ';' | Where-Object { -not [string]::IsNullOrWhiteSpace($_) }
        }

        $alreadyInUserPath = $false
        foreach ($entry in $existingEntries) {
            if ($entry.Trim().TrimEnd($trimChars).Equals($normalizedTarget, [System.StringComparison]::OrdinalIgnoreCase)) {
                $alreadyInUserPath = $true
                break
            }
        }

        if ($alreadyInUserPath) {
            Write-Host "[ok] '$TargetBinDir' is already in your User PATH" -ForegroundColor Green
        } else {
            $updatedEntries = @($existingEntries) + @($normalizedTarget)
            $updatedUserPath = $updatedEntries -join ';'
            [Environment]::SetEnvironmentVariable("Path", $updatedUserPath, "User")
            Write-Host "[ok] Added '$TargetBinDir' to your User PATH" -ForegroundColor Green
        }
    } else {
        $shellName = if ($env:SHELL) { Split-Path -Leaf $env:SHELL } else { "sh" }
        $rcTarget = switch ($shellName) {
            "zsh"  { Join-Path $HOME ".zshrc" }
            "bash" { Join-Path $HOME ".bashrc" }
            default { Join-Path $HOME ".profile" }
        }
        $existingRc = if (Test-Path $rcTarget) { Get-Content -Path $rcTarget -Raw } else { "" }
        if ($existingRc -and $existingRc.Contains($normalizedTarget)) {
            Write-Host "[ok] PATH entry for '$TargetBinDir' already present in $rcTarget" -ForegroundColor Green
        } else {
            Add-Content -Path $rcTarget -Value "`n# Added by QuantaGlia installer`nexport PATH=`"${normalizedTarget}:`$PATH`""
            Write-Host "[ok] Added '$TargetBinDir' to $rcTarget" -ForegroundColor Green
        }
    }

    # Update current PowerShell session PATH so glia works immediately
    $sessionEntries = @()
    if (-not [string]::IsNullOrWhiteSpace($env:PATH)) {
        $sessionEntries = $env:PATH -split [regex]::Escape([string]$sep) | Where-Object { -not [string]::IsNullOrWhiteSpace($_) }
    }

    $cmp = if ($IsWindowsHost) { [System.StringComparison]::OrdinalIgnoreCase } else { [System.StringComparison]::Ordinal }
    $alreadyInSessionPath = $false
    foreach ($entry in $sessionEntries) {
        if ($entry.Trim().TrimEnd($trimChars).Equals($normalizedTarget, $cmp)) {
            $alreadyInSessionPath = $true
            break
        }
    }

    if (-not $alreadyInSessionPath) {
        $env:PATH = "$normalizedTarget$sep$($env:PATH)"
        Write-Host "[ok] Added '$TargetBinDir' to the current session PATH" -ForegroundColor Green
    }
}

# The top of a quanta_tissu checkout, given it or its tissdb directory, or "".
function Find-TissdbCheckout {
    param([string]$Candidate)
    if ([string]::IsNullOrWhiteSpace($Candidate)) { return "" }
    foreach ($dir in @($Candidate, (Join-Path $Candidate ".."))) {
        if ((Test-Path (Join-Path $dir (Join-Path "tissdb" "Makefile"))) -and
            (Test-Path (Join-Path $dir (Join-Path "tissdb" "main.cpp"))) -and
            (Test-Path (Join-Path $dir "quanta_tissu") -PathType Container)) {
            return (Resolve-Path $dir).Path
        }
    }
    return ""
}

# Whether something listens on the port of this computer.
function Test-PortInUse {
    param([int]$Port)
    $client = New-Object System.Net.Sockets.TcpClient
    try {
        $attempt = $client.ConnectAsync("127.0.0.1", $Port)
        $connected = $attempt.Wait(1500) -and $client.Connected
        return $connected
    } catch {
        $refused = $false
        return $refused
    } finally {
        $client.Dispose()
    }
}

# A line of glia tissdb status, such as tissdb_plugin_on, or "".
function Get-TissdbFact {
    param([string]$Binary, [string]$Key)
    if (-not (Test-Path $Binary)) { return "" }
    $prevPref = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        $lines = @(& $Binary tissdb status 2>$null)
    } finally {
        $ErrorActionPreference = $prevPref
    }
    foreach ($line in $lines) {
        if ("$line" -match "^$Key = (.*)$") { return $Matches[1].Trim() }
    }
    return ""
}

function Invoke-GliaInstall {
    if ($Help) {
        Show-Usage
        return
    }

    # Resolve defaults with environment variable overrides
    $resolvedBinDir = $BinDir
    if (-not [string]::IsNullOrWhiteSpace($Prefix)) {
        $resolvedBinDir = Join-Path $Prefix "bin"
    } elseif ([string]::IsNullOrWhiteSpace($resolvedBinDir)) {
        if (-not [string]::IsNullOrWhiteSpace($env:GLIA_BIN_DIR)) {
            $resolvedBinDir = $env:GLIA_BIN_DIR
        } else {
            $resolvedBinDir = Join-Path $HOME $DefaultBinSubpath
        }
    }
    $resolvedBinDir = Expand-HomePath $resolvedBinDir

    $resolvedGliaHome = $GliaHome
    if ([string]::IsNullOrWhiteSpace($resolvedGliaHome)) {
        if (-not [string]::IsNullOrWhiteSpace($env:GLIA_HOME)) {
            $resolvedGliaHome = $env:GLIA_HOME
        } else {
            $resolvedGliaHome = Join-Path $HOME ".glia"
        }
    }
    $resolvedGliaHome = Expand-HomePath $resolvedGliaHome

    $resolvedSourceParam = $SourceDir
    if ([string]::IsNullOrWhiteSpace($resolvedSourceParam) -and -not [string]::IsNullOrWhiteSpace($env:GLIA_SOURCE_DIR)) {
        $resolvedSourceParam = $env:GLIA_SOURCE_DIR
    }
    $resolvedSourceParam = Expand-HomePath $resolvedSourceParam

    $forceClone = $false
    $resolvedRepoUrl = $RepoUrl
    if (-not [string]::IsNullOrWhiteSpace($resolvedRepoUrl)) {
        $forceClone = $true
    } elseif (-not [string]::IsNullOrWhiteSpace($env:GLIA_REPO_URL)) {
        $resolvedRepoUrl = $env:GLIA_REPO_URL
        $forceClone = $true
    } else {
        $resolvedRepoUrl = $DefaultRepoUrl
    }

    $resolvedRef = $Ref
    if (-not [string]::IsNullOrWhiteSpace($resolvedRef)) {
        $forceClone = $true
    } elseif (-not [string]::IsNullOrWhiteSpace($env:GLIA_REF)) {
        $resolvedRef = $env:GLIA_REF
        $forceClone = $true
    }

    $runTests = $WithTests.IsPresent -or ($env:GLIA_WITH_TESTS -eq "1")
    $skipPath = $NoPath.IsPresent -or ($env:GLIA_NO_PATH -eq "1")

    $tissdbSource = if ($TissdbSource) { $TissdbSource } else { "$env:GLIA_TISSDB_SOURCE" }
    $tissdbPortText = if ($TissdbPort) { $TissdbPort } else { "$env:GLIA_TISSDB_PORT" }
    $tissdbRepository = if ($TissdbRepository) { $TissdbRepository } else { "$env:GLIA_TISSDB_REPOSITORY" }
    # Any of the TissDB options asks for TissDB.
    $withTissdb = $WithTissdb.IsPresent -or ($env:GLIA_WITH_TISSDB -eq "1") -or
                  -not [string]::IsNullOrWhiteSpace("$tissdbSource$tissdbPortText$tissdbRepository")
    if ([string]::IsNullOrWhiteSpace($tissdbPortText)) { $tissdbPortText = "9876" }
    $tissdbPort = 0
    if (-not [int]::TryParse($tissdbPortText, [ref]$tissdbPort) -or $tissdbPort -lt 1024 -or $tissdbPort -gt 65535) {
        throw "-TissdbPort needs a number from 1024 to 65535, not '$tissdbPortText'"
    }
    $tissdbSource = Expand-HomePath $tissdbSource
    $tissdbRepository = Expand-HomePath $tissdbRepository

    if ($Uninstall) {
        $installedExe = Join-Path $resolvedBinDir $BinName
        # The data goes back into the data directory, with a backup, before glia goes.
        $env:GLIA_HOME = $resolvedGliaHome
        if ((Get-TissdbFact $installedExe "tissdb_plugin_on") -eq "1") {
            Write-Host "The TissDB plugin is on: exporting its database into the data directory first..." -ForegroundColor Blue
            & $installedExe tissdb off --yes
            if ($LASTEXITCODE -ne 0) {
                throw "The TissDB plugin couldn't be turned off, so nothing was removed."
            }
        }
        if (Test-Path $installedExe) {
            Remove-Item -Path $installedExe -Force
            Write-Host "[ok] Removed $installedExe" -ForegroundColor Green
        } else {
            Write-Host "[warn] No installed binary found at $installedExe" -ForegroundColor Yellow
        }
        foreach ($companion in $CompanionNames) {
            $installedCompanion = Join-Path $resolvedBinDir $companion
            if (Test-Path $installedCompanion) {
                Remove-Item -Path $installedCompanion -Force
                Write-Host "[ok] Removed $installedCompanion" -ForegroundColor Green
            }
        }
        Write-Host "Note: user data in $resolvedGliaHome was left untouched."
        return
    }

    $platformLabel = if ($IsWindowsHost) { "Windows" } else { "Unix/pwsh" }
    Write-Host "====================================================" -ForegroundColor Blue
    Write-Host "     QuantaGlia (glia) Installer ($platformLabel)   " -ForegroundColor Blue
    Write-Host "====================================================" -ForegroundColor Blue

    $workDir = Join-Path ([System.IO.Path]::GetTempPath()) ("quanta_glia-install-" + [System.Guid]::NewGuid().ToString("N"))
    New-Item -ItemType Directory -Path $workDir | Out-Null

    $previousGliaHome = $env:GLIA_HOME
    $hadPreviousGliaHome = Test-Path Env:GLIA_HOME
    $previousLocation = Get-Location

    $script:stepNumber = 0
    $script:stepCount = if ($withTissdb) { 8 } else { 5 }
    function Write-Step([string]$Text) {
        $script:stepNumber += 1
        Write-Host "`n[$($script:stepNumber)/$($script:stepCount)] $Text" -ForegroundColor Yellow
    }
    $tissdbExpectedOn = $false
    $tissdbSummary = ""

    try {
        # --- Step 1: Locate or fetch source ---
        Write-Step "Locating QuantaGlia source..."
        $resolvedSource = ""

        if (-not [string]::IsNullOrWhiteSpace($resolvedSourceParam)) {
            if (-not (Test-QuantaGliaRepo $resolvedSourceParam)) {
                throw "Directory '$resolvedSourceParam' does not look like a QuantaGlia checkout."
            }
            $resolvedSource = (Resolve-Path $resolvedSourceParam).Path
            Write-Host "[ok] Using local source: $resolvedSource" -ForegroundColor Green
        } elseif (-not $forceClone) {
            if (-not [string]::IsNullOrWhiteSpace($PSScriptRoot)) {
                if (Test-QuantaGliaRepo $PSScriptRoot) {
                    $resolvedSource = (Resolve-Path $PSScriptRoot).Path
                } else {
                    $parentDir = Split-Path -Parent $PSScriptRoot
                    if (Test-QuantaGliaRepo $parentDir) {
                        $resolvedSource = (Resolve-Path $parentDir).Path
                    }
                }
            }

            if ([string]::IsNullOrWhiteSpace($resolvedSource)) {
                $cwd = (Get-Location).Path
                if (Test-QuantaGliaRepo $cwd) {
                    $resolvedSource = $cwd
                }
            }

            if (-not [string]::IsNullOrWhiteSpace($resolvedSource)) {
                Write-Host "[ok] Detected local checkout: $resolvedSource" -ForegroundColor Green
            }
        }

        if ([string]::IsNullOrWhiteSpace($resolvedSource)) {
            $resolvedSource = Join-Path $workDir "src"
            Invoke-GitClone -Url $resolvedRepoUrl -GitRef $resolvedRef -Destination $resolvedSource
            if (-not (Test-QuantaGliaRepo $resolvedSource)) {
                throw "Cloned repository does not appear to contain QuantaGlia source files."
            }
            Write-Host "[ok] Downloaded source to temporary workspace" -ForegroundColor Green
        }

        # --- TissDB comes first, as it is what most often fails ---
        $tissdbSrc = ""
        if ($withTissdb) {
            Write-Step "Locating the TissDB source..."
            # A port in use is found out now, before anything is built. Glia's own server can use its port.
            if ((Get-TissdbFact (Join-Path $resolvedBinDir $BinName) "tissdb_plugin_on") -ne "1" -and (Test-PortInUse $tissdbPort)) {
                throw "Port $tissdbPort is in use. Give another with -TissdbPort."
            }
            if (-not [string]::IsNullOrWhiteSpace($tissdbSource)) {
                $tissdbSrc = Find-TissdbCheckout $tissdbSource
                if (-not $tissdbSrc) {
                    throw "'$tissdbSource' isn't a quanta_tissu checkout: it needs tissdb/Makefile, tissdb/main.cpp and quanta_tissu/."
                }
                Write-Host "[ok] Using the TissDB source at $tissdbSrc" -ForegroundColor Green
            } else {
                $cloneDir = Join-Path $resolvedGliaHome (Join-Path "tissdb" "src")
                $tissdbSrc = Find-TissdbCheckout $cloneDir
                if ($tissdbSrc) {
                    Write-Host "[ok] Using the TissDB source cloned before, at $tissdbSrc" -ForegroundColor Green
                } else {
                    if (-not (Get-Command git -ErrorAction SilentlyContinue)) {
                        throw "git is needed to clone TissDB. Install git, or give -TissdbSource DIR."
                    }
                    $fresh = "$cloneDir.new"
                    if (Test-Path $fresh) { Remove-Item -Recurse -Force $fresh }
                    New-Item -ItemType Directory -Path (Split-Path -Parent $cloneDir) -Force | Out-Null
                    & git clone --depth 1 $DefaultTissdbUrl $fresh
                    if ($LASTEXITCODE -ne 0 -or -not (Find-TissdbCheckout $fresh)) { throw "Failed to clone $DefaultTissdbUrl." }
                    if (Test-Path $cloneDir) { Remove-Item -Recurse -Force $cloneDir }
                    Move-Item $fresh $cloneDir
                    $tissdbSrc = Find-TissdbCheckout $cloneDir
                    Write-Host "[ok] Cloned TissDB into $tissdbSrc" -ForegroundColor Green
                }
            }

            Write-Step "Building TissDB (a few minutes)..."
            $make = ""
            foreach ($candidate in @("make", "mingw32-make", "gmake")) {
                if (Get-Command $candidate -ErrorAction SilentlyContinue) { $make = $candidate; break }
            }
            if (-not $make) {
                throw "make is needed to build TissDB, with a C++17 compiler. On Windows, run setup.ps1 first: it installs MSYS2's g++ and make."
            }
            $tissdbBuild = Join-Path $resolvedGliaHome (Join-Path "tissdb" "build")
            $buildLog = Join-Path $resolvedGliaHome (Join-Path "tissdb" "build.log")
            New-Item -ItemType Directory -Path $tissdbBuild -Force | Out-Null
            $prevPref = $ErrorActionPreference
            $ErrorActionPreference = "Continue"
            & $make -C (Join-Path $tissdbSrc "tissdb") "BUILD_DIR=$($tissdbBuild -replace '\\', '/')" all *> $buildLog
            $made = $LASTEXITCODE
            $ErrorActionPreference = $prevPref
            $serverName = if ($IsWindowsHost) { "tissdb.exe" } else { "tissdb" }
            if ($made -ne 0 -or -not (Test-Path (Join-Path $tissdbBuild $serverName))) {
                Get-Content $buildLog -Tail 8 | Out-Host
                throw "TissDB didn't build, so glia wasn't installed. The whole output is in $buildLog."
            }
            Write-Host "[ok] Built $(Join-Path $tissdbBuild $serverName)" -ForegroundColor Green
        }

        # --- Step 2: Check toolchain & build ---
        Write-Step "Checking toolchain and building glia..."
        if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
            throw "CMake (3.16+) is required to build QuantaGlia. Install CMake (e.g. 'winget install Kitware.CMake') and try again."
        }
        $cmakeVersion = (cmake --version | Select-Object -First 1)
        Write-Host "[ok] Build system: $cmakeVersion" -ForegroundColor Green

        $buildDir = Join-Path $workDir "build"
        New-Item -ItemType Directory -Path $buildDir | Out-Null

        $env:GLIA_HOME = $resolvedGliaHome

        if (-not (Invoke-CMakeConfigure -SourcePath $resolvedSource -BuildPath $buildDir)) {
            throw "CMake configuration failed. Ensure Visual Studio C++ Build Tools, MinGW-w64, or g++/clang++ is installed."
        }

        # Ensure statically linked binary when building with MinGW on Windows so glia.exe
        # runs from any shell without requiring MinGW runtime DLLs in PATH.
        if ($IsWindowsHost -and (Test-CMakeUsingMinGW $buildDir)) {
            & cmake -S $resolvedSource -B $buildDir "-DCMAKE_EXE_LINKER_FLAGS=-static -static-libgcc -static-libstdc++"
            if ($LASTEXITCODE -ne 0) {
                throw "CMake reconfiguration for static MinGW linking failed."
            }
        }

        & cmake --build $buildDir --target glia --config Release --parallel
        if ($LASTEXITCODE -ne 0) {
            & cmake --build $buildDir --target glia --config Release
            if ($LASTEXITCODE -ne 0) {
                throw "Compilation of 'glia' failed."
            }
        }

        $builtBinary = ""
        foreach ($candidate in @(
            (Join-Path $buildDir "Release\glia.exe"),
            (Join-Path $buildDir "glia.exe"),
            (Join-Path $buildDir "Release\glia"),
            (Join-Path $buildDir "glia")
        )) {
            if (Test-Path $candidate) {
                $builtBinary = $candidate
                break
            }
        }

        if ([string]::IsNullOrWhiteSpace($builtBinary)) {
            throw "Build completed without producing 'glia.exe'."
        }
        Write-Host "[ok] Built $builtBinary" -ForegroundColor Green

        # --- Step 3: Optional verification tests ---
        if ($runTests) {
            Write-Step "Running verification tests..."
            & cmake --build $buildDir --target sorrel_test --config Release --parallel
            $testBinary = ""
            foreach ($candidate in @(
                (Join-Path $buildDir "Release\sorrel_test.exe"),
                (Join-Path $buildDir "sorrel_test.exe")
            )) {
                if (Test-Path $candidate) {
                    $testBinary = $candidate
                    break
                }
            }
            if (-not [string]::IsNullOrWhiteSpace($testBinary)) {
                Set-Location $resolvedSource
                "" | & $testBinary
                if ($LASTEXITCODE -eq 0) {
                    Write-Host "[ok] Verification tests passed" -ForegroundColor Green
                } else {
                    Write-Host "[warn] Some verification tests reported failures; continuing installation." -ForegroundColor Yellow
                }
                Set-Location $previousLocation
            } else {
                Write-Host "[warn] sorrel_test binary not found; skipping verification suite." -ForegroundColor Yellow
            }
        } else {
            Write-Step "Skipping optional SDD test suite (pass -WithTests to run it)..."
        }

        # --- Step 4: Install binary and rules ---
        Write-Step "Installing glia binary and rules..."
        if (-not (Test-Path $resolvedBinDir)) {
            New-Item -ItemType Directory -Path $resolvedBinDir -Force | Out-Null
        }
        $resolvedBinDir = (Resolve-Path $resolvedBinDir).Path

        $destBinary = Join-Path $resolvedBinDir $BinName
        Copy-Item -Path $builtBinary -Destination $destBinary -Force
        if (-not $IsWindowsHost -and (Get-Command chmod -ErrorAction SilentlyContinue)) {
            & chmod 755 $destBinary
        }
        Write-Host "[ok] Installed binary to $destBinary" -ForegroundColor Green

        foreach ($companion in $CompanionNames) {
            $builtCompanion = Join-Path (Split-Path -Parent $builtBinary) $companion
            if (-not (Test-Path $builtCompanion)) {
                throw "Build completed without producing '$companion'."
            }
            $destCompanion = Join-Path $resolvedBinDir $companion
            Copy-Item -Path $builtCompanion -Destination $destCompanion -Force
            if (-not $IsWindowsHost -and (Get-Command chmod -ErrorAction SilentlyContinue)) {
                & chmod 755 $destCompanion
            }
            Write-Host "[ok] Installed $companion to $destCompanion" -ForegroundColor Green
        }

        Install-RulesFile -RulesSource (Join-Path $resolvedSource (Join-Path "data" "rules.xml")) -TargetGliaHome $resolvedGliaHome

        # --- The plugin is turned on by glia itself, as File > Plugins does it ---
        if ($withTissdb) {
            Write-Step "Turning the TissDB plugin on..."
            if ((Get-TissdbFact $destBinary "tissdb_plugin_on") -eq "1") {
                # Importing again would put the files over records changed in TissDB.
                & $destBinary tissdb restart
                if ($LASTEXITCODE -ne 0) { Write-Host "[warn] TissDB couldn't be restarted." -ForegroundColor Yellow; exit 3 }
                $tissdbExpectedOn = $true
                $tissdbSummary = "on: the new server holds the records it had"
            } elseif ((Get-TissdbFact $destBinary "tissdb_installed") -eq "1") {
                Write-Host "[ok] The TissDB plugin was installed before and is off. 'glia tissdb on' restores a backup or installs afresh." -ForegroundColor Green
                $tissdbSummary = "installed, off: run 'glia tissdb on' to restore a backup or install afresh"
            } else {
                $repository = $tissdbRepository
                $temporary = $resolvedSource.StartsWith($workDir)
                if (-not $repository -and -not $temporary) { $repository = $resolvedSource }
                if (-not $repository) {
                    Write-Host "[warn] glia was installed from a temporary clone, so there is no repository to keep in TissDB." -ForegroundColor Yellow
                    $tissdbSummary = "built: run 'glia tissdb on' in your glia checkout to turn it on"
                } else {
                    if (-not (Test-Path (Join-Path $repository "data") -PathType Container)) {
                        throw "'$repository' has no data directory to keep in TissDB."
                    }
                    Set-Location $repository
                    & $destBinary tissdb on --source=local "--path=$tissdbSrc" "--port=$tissdbPort" --yes
                    $turnedOn = $LASTEXITCODE
                    Set-Location $previousLocation
                    if ($turnedOn -ne 0) {
                        Write-Host "[warn] glia is installed, but the TissDB plugin couldn't be turned on. It stays off." -ForegroundColor Yellow
                        exit 3
                    }
                    $tissdbExpectedOn = $true
                    $tissdbSummary = "on: $(Join-Path $repository 'data') is kept in TissDB on port $tissdbPort"
                }
            }
        }

        # --- Step 5: Configure PATH and verify execution from outside repo ---
        Write-Step "Configuring PATH and verifying installation..."
        if (-not $skipPath) {
            Add-ToUserPath -TargetBinDir $resolvedBinDir
        } else {
            Write-Host "[ok] Skipped PATH modification (-NoPath)" -ForegroundColor Green
        }

        $smokeDir = Join-Path $workDir "verify"
        New-Item -ItemType Directory -Path $smokeDir | Out-Null
        Set-Location $smokeDir

        $aboutOutput = & $destBinary about
        if ($LASTEXITCODE -ne 0) {
            throw "Installed binary failed smoke test ('glia about')."
        }
        & $destBinary help | Out-Null
        if ($LASTEXITCODE -ne 0) {
            throw "Installed binary failed smoke test ('glia help')."
        }
        & $destBinary plan status | Out-Null
        if ($LASTEXITCODE -ne 0) {
            throw "Installed binary failed smoke test ('glia plan status')."
        }
        "q" | & $destBinary status | Out-Null
        if ($LASTEXITCODE -ne 0) {
            throw "Installed binary failed smoke test ('glia status')."
        }

        $firstLine = ($aboutOutput | Select-Object -First 1)
        Write-Host "[ok] Verified executable: $firstLine" -ForegroundColor Green
        if ($withTissdb -and $tissdbExpectedOn) {
            if ((Get-TissdbFact $destBinary "tissdb_plugin_on") -ne "1") { throw "The TissDB plugin isn't on after installing." }
            if ((Get-TissdbFact $destBinary "tissdb_server_answers") -ne "1") { throw "The TissDB server doesn't answer on port $tissdbPort." }
            Write-Host "[ok] Verified TissDB: the plugin is on, and the server answers on port $tissdbPort" -ForegroundColor Green
        }

        Write-Host "`n====================================================" -ForegroundColor Green
        Write-Host "    QuantaGlia is installed and ready to run!       " -ForegroundColor Green
        Write-Host "====================================================" -ForegroundColor Green
        Write-Host "Binary: $destBinary"
        Write-Host "Rules:  $(Join-Path $resolvedGliaHome 'rules.xml')"
        Write-Host "Run TUI: glia              (press 0 for the Planning panel, H for keys, Q to quit)"
        Write-Host "Agent:   glia plan status  (edit ~/.glia/workflow/workflow.md concurrently)"
        Write-Host "Help:    glia --help"
        if ($withTissdb) { Write-Host "TissDB:  $tissdbSummary" }
        Write-Host ""
    } finally {
        Set-Location $previousLocation
        if ($hadPreviousGliaHome) {
            $env:GLIA_HOME = $previousGliaHome
        } else {
            Remove-Item Env:GLIA_HOME -ErrorAction SilentlyContinue
        }
        if (Test-Path $workDir) {
            Remove-Item -Recurse -Force -ErrorAction SilentlyContinue $workDir
        }
    }
}

Invoke-GliaInstall
}
