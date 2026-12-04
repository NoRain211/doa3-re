# Play DOA3 on the local Release build: pwsh tools/play.ps1 [-Build] [-VSync] [-Version "Japan 3.1"]
param([switch]$Build, [switch]$VSync, [string]$Version)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
# The launchers record every built version in private\build.json, most recently
# built last; a build older than that is USA 3.0 in play-disc and build\recomp-program.
# A version plays while its runner and its play folder exist.
$record = try { Get-Content (Join-Path $root 'private\build.json') -Raw -ErrorAction Stop | ConvertFrom-Json } catch { $null }
if ($record -and $null -ne $record.installed) { $versions = @($record.installed) }
else {
    $versions = @([pscustomobject]@{
        version = if ($record -and $record.version) { $record.version } else { 'USA 3.0' }
        play_disc = if ($record -and $record.play_disc) { $record.play_disc } else { 'play-disc' }
        xbe = if ($record -and $record.xbe) { $record.xbe } else { 'default.xbe' }
        build_dir = 'build/recomp-program' })
}
# -Build compiles a configured build folder that has no runner yet.
$versions = @($versions | Where-Object {
    (Test-Path -LiteralPath (Join-Path $root ($_.build_dir + $(if ($Build) { '/CMakeCache.txt' } else { '/recomp_program_runner.exe' })))) -and
    (Test-Path -LiteralPath (Join-Path $root ('private\' + $_.play_disc))) })
if ($Version) {
    $chosen = $versions | Where-Object { $_.version -eq $Version } | Select-Object -First 1
    if (-not $chosen) {
        $installed = if ($versions) { ($versions | ForEach-Object version) -join ', ' } else { 'nothing yet' }
        throw "Dead or Alive 3 $Version is not installed. Installed: $installed"
    }
} else {
    $saved = try { Get-Content (Join-Path $root 'private\launcher.json') -Raw -ErrorAction Stop | ConvertFrom-Json } catch { $null }
    $chosen = $versions | Where-Object { $_.version -eq $saved.version } | Select-Object -First 1
    if (-not $chosen) { $chosen = $versions | Select-Object -Last 1 }
}
if (-not $chosen) { throw 'The game is not built yet. Build it with tools/build_game.py, or with Launcher.exe.' }
$buildDir = Join-Path $root $chosen.build_dir
$exe = Join-Path $buildDir 'recomp_program_runner.exe'
if ($Build) {
    $cache = Join-Path $buildDir 'CMakeCache.txt'
    if ((Test-Path $cache) -and -not (Select-String -LiteralPath $cache -Pattern '^CMAKE_GENERATOR:INTERNAL=MinGW Makefiles$' -Quiet)) {
        throw "$buildDir is an older Visual Studio or w64devkit build. Rebuild it once with tools/build_game.py."
    }
    # tools/build_game.py configures with llvm-mingw's Clang and make and Kitware's CMake.
    $py = if (Get-Command py -ErrorAction SilentlyContinue) { 'py' } else { 'python' }
    $tools = & $py -c "import os, sys; sys.path.insert(0, sys.argv[1]); import build_game; print(os.pathsep.join(map(str, build_game.windows_tools())))" $PSScriptRoot |
        Select-Object -Last 1
    if ($LASTEXITCODE -or -not $tools) { throw "Could not set up llvm-mingw and CMake; run tools/build_game.py once." }
    $env:PATH = $tools + ";$env:PATH"
    cmake --build $buildDir --target recomp_program_runner
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
if (-not (Test-Path $exe)) {
    throw "No runner at $exe. Build it with tools/build_game.py, or configure its build folder (docs/bring-up.md) and pass -Build."
}

# A hard-linked view of the extracted disc keeps the game's cache and saves
# (.recomp-storage) out of the source disc. The first boots fill the cache.
# The build records the disc it built from; copies cover other drives.
$pathFile = Join-Path $root 'private\disc-path.txt'
$source = if (Test-Path $pathFile) { (Get-Content $pathFile -TotalCount 1).Trim() }
          else { Join-Path $root 'private\imported-disc\disc' }
$source = (Resolve-Path -LiteralPath $source).Path.TrimEnd('\')
$disc = Join-Path $root ('private\' + $chosen.play_disc)
$xbeName = $chosen.xbe
if (-not (Test-Path $disc)) {
    # Fill a staging folder so an interrupted copy is never taken as complete.
    $staging = "$disc.tmp"
    if (Test-Path $staging) { Remove-Item -LiteralPath $staging -Recurse -Force }
    Get-ChildItem -LiteralPath $source -File -Recurse | ForEach-Object {
        $file = $_.FullName
        $relative = $file.Substring($source.Length + 1)
        if ($relative -like '.recomp-storage\*') { return }
        $target = Join-Path $staging $relative
        New-Item -ItemType Directory -Force (Split-Path $target) | Out-Null
        try { New-Item -ItemType HardLink -Path $target -Target $file -ErrorAction Stop | Out-Null }
        catch { Copy-Item -LiteralPath $file -Destination $target }
    }
    Rename-Item -LiteralPath $staging -NewName (Split-Path $disc -Leaf)
}

# The swimsuit switch: DOAXBV swimsuits built from the player's DOAXBV disc
# (an .iso or its extracted folder). On unless the launcher turned it off.
$swimsuits = $true
$saved = $null
try { $saved = Get-Content (Join-Path $root 'private\launcher.json') -Raw -ErrorAction Stop | ConvertFrom-Json
      if ($null -ne $saved.swimsuits) { $swimsuits = [bool]$saved.swimsuits } } catch {}
if (-not $env:RECOMP_KEYBOARD_PORT -and $saved -and $null -ne $saved.keyboardPort) {
    $kbPort = [Math]::Min([Math]::Max([int]$saved.keyboardPort, 0), 3)
    $env:RECOMP_KEYBOARD_PORT = "$kbPort"
}
if (-not $env:RECOMP_KEYBOARD_SETTINGS) {
    $env:RECOMP_KEYBOARD_SETTINGS = Join-Path $root 'private\keyboard.json'
}
if ($swimsuits -and -not $env:RECOMP_DOAXBV_DISC) {
    $doaxbvFile = Join-Path $root 'private\doaxbv-path.txt'
    $remembered = if (Test-Path $doaxbvFile) { (Get-Content $doaxbvFile -TotalCount 1).Trim() }
    if ($remembered -and (Test-Path -LiteralPath $remembered)) { $env:RECOMP_DOAXBV_DISC = $remembered }
    else {
        # None chosen: a DOAXBV .iso or extracted folder (datahdd.afs and datadvd.afs) in private\,
        # or the disc of a doaxbv-re checkout beside this one. Remembered for the launcher.
        $private = Join-Path $root 'private'
        $found = Get-ChildItem $private -Filter *.iso -ErrorAction SilentlyContinue |
            Where-Object { $_.Name -match 'xtreme|doax|beach' } | Select-Object -First 1 -ExpandProperty FullName
        if (-not $found) {
            $sister = Join-Path (Split-Path $root) 'doaxbv-re\private\disc'
            $found = "$private\*\datahdd.afs", "$private\*\*\datahdd.afs", "$sister\datahdd.afs", "$sister\*\datahdd.afs" |
                ForEach-Object { Get-ChildItem $_ -File -ErrorAction SilentlyContinue } |
                Where-Object { Test-Path (Join-Path $_.DirectoryName 'datadvd.afs') } |
                Select-Object -First 1 -ExpandProperty DirectoryName
        }
        if ($found) { $env:RECOMP_DOAXBV_DISC = $found; [IO.File]::WriteAllText($doaxbvFile, $found) }
    }
}
$packed = Join-Path $root 'recipes\doaxbv-suits.pack.gz'
if (-not (Test-Path $packed)) { $packed = Join-Path $root 'private\doaxbv-suits.pack.gz' }
$pack = Join-Path $root 'private\doaxbv-suits.pack'
if ($swimsuits -and $env:RECOMP_DOAXBV_DISC -and (Test-Path $packed)) {
    if (-not (Test-Path $pack) -or (Get-Item $pack).LastWriteTime -lt (Get-Item $packed).LastWriteTime) {
        $in = [IO.File]::OpenRead($packed); $out = [IO.File]::Create("$pack.tmp")
        $gz = New-Object IO.Compression.GZipStream($in, [IO.Compression.CompressionMode]::Decompress)
        $gz.CopyTo($out); $gz.Dispose(); $out.Dispose(); $in.Dispose()
        Move-Item -Force "$pack.tmp" $pack
    }
    $env:RECOMP_COSTUME_PACK = $pack
    if ($saved -and $saved.swimsuit_start_favorite) { $env:RECOMP_COSTUME_START_FAVORITE = '1' }
}

# Test-harness settings would speed the game up or stop it after a timeout.
Remove-Item Env:RECOMP_UNPACED, Env:RECOMP_WATCHDOG_MS -ErrorAction SilentlyContinue
$logs = Join-Path $root 'private\play-logs'
New-Item -ItemType Directory -Force $logs | Out-Null
$log = Join-Path $logs ((Get-Date -Format 'yyyyMMdd-HHmmss') + '.log')
# Win32_Process.Create detaches the runner from this shell's job; a launcher or
# agent shell that exits otherwise sends the game window a close request.
# It starts from the WMI service's environment, so pass ours (the launcher's
# RECOMP_* settings) explicitly.
$vars = [string[]](Get-ChildItem Env: | ForEach-Object { "$($_.Name)=$($_.Value)" })
$startup = New-CimInstance -ClassName Win32_ProcessStartup -ClientOnly -Property @{ EnvironmentVariables = $vars }
$cmd = 'cmd /c ""{0}" --xbe "{1}"{2} 2>"{3}" >"{3}.out""' -f $exe, (Join-Path $disc $xbeName), $(if ($VSync) { ' --vsync' } else { '' }), $log
$res = Invoke-CimMethod -ClassName Win32_Process -MethodName Create -Arguments @{ CommandLine = $cmd; CurrentDirectory = $root; ProcessStartupInformation = $startup }
if ($res.ReturnValue) { throw "Could not start the runner (Win32_Process.Create returned $($res.ReturnValue))." }
"pid=$($res.ProcessId) log=$log"
# Detached, so the exit code is lost; a runner gone within seconds failed to start.
Start-Sleep -Seconds 5
if (-not (Get-Process -Id $res.ProcessId -ErrorAction SilentlyContinue)) {
    Get-Content -LiteralPath $log -Tail 20 -ErrorAction SilentlyContinue
    Write-Error "The runner exited during startup; see $log" -ErrorAction Continue
    exit 1
}
