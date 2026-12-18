<#
.SYNOPSIS
  Builds the Latiddo boards on this PC, like the CI (.github/workflows/latiddo-proto.yml), at no cost.

.DESCRIPTION
  The same steps as the CI, from a commit (never from uncommitted changes):
    1. the PC unit tests (the same list as the CI; zig c++ for Windows instead of g++ on Linux:
       zones_test skips its summer-time checks on Windows, the CI runs them);
    2. per board, in its own git worktree (WorkDir\diy, WorkDir\waveshare: each keeps its build/
       and only rebuilds what changed): the ESP-IDF fixed by the CI ($IdfPath, v6.1.1-568-gc43d665a96c),
       the component versions of the CI (pinned-dependencies.lock), the portal page generated
       again (gen_portal.py -> latiddo_portal_page.h; a warning if the committed one was old), then
       `python scripts/build.py <board> --language es-ES --wake-word custom`;
    3. the same sdkconfig checks, and OutDir\<board>\ with what the CI artifact has: merged-binary.bin,
       xiaozhi.bin, INFO.txt (cut_firmware.py, SHA-256), assets-heygigi.bin (0.6.32,
       make_wake_assets.py: the assets with the «Hey Gigi» word) and licenses\ (collect_licenses.py),
       plus app_0x20000.bin (the whole ota_0, to flash the app alone).
  The binaries carry their build date and time, so their SHA-256 differs from any other build
  (also between two CI runs): against the CI's, the app differs only in that time and the hashes
  that follow from it (about 70 bytes, same size), and the assets are byte for byte the same.

.PARAMETER IdfPath
  The ESP-IDF folder (the one with export.ps1). Default: the LATIDDO_IDF environment variable.
.PARAMETER WorkDir
  Where the build worktrees go (diy, waveshare, tests). Default: LATIDDO_WORK.
.PARAMETER OutDir
  Where the binaries go (OutDir\<commit>\<board>). Default: LATIDDO_OUT.
.PARAMETER Python
  A Python with the ziglang package (for the PC tests). Default: LATIDDO_PYTHON.

.EXAMPLE
  $env:LATIDDO_IDF = "D:\esp\esp-idf-v6.1"; $env:LATIDDO_WORK = "D:\latiddo\work"
  $env:LATIDDO_OUT = "D:\latiddo\out"; $env:LATIDDO_PYTHON = "D:\latiddo\venv\Scripts\python.exe"
  pwsh main\boards\latiddo-common\tools\build_local.ps1                    # both boards, HEAD
  pwsh main\boards\latiddo-common\tools\build_local.ps1 -Board waveshare   # one board
  pwsh main\boards\latiddo-common\tools\build_local.ps1 -Ref 1af8aad -NoTests
  pwsh main\boards\latiddo-common\tools\build_local.ps1 -Board diy -Fast  # a quick one, only to test

.PARAMETER Fast
  0.6.32: a quick build only to test on a board (about 1-2 min a board instead of 4-25). No PC tests,
  no reconfigure (only `idf.py build`: what changed is compiled again and linked), no merged binary,
  assets or licenses: only xiaozhi.bin (flash it at 0x20000) and INFO.txt, in OutDir\<commit>\<board>-fast.
  If something the configuration depends on changed since the last full build of that worktree
  (sdkconfig.defaults*, the board's config.json, the component lock, a CMakeLists.txt or
  idf_component.yml, the ESP-IDF, or files added or removed under main/), it does the full build
  instead and says so. Never for publishing: make_robot_release.py refuses a fast build.
#>
param(
    [ValidateSet("diy", "waveshare", "both")] [string]$Board = "both",
    [string]$Ref = "HEAD",
    [string]$IdfPath = $env:LATIDDO_IDF,
    [string]$WorkDir = $env:LATIDDO_WORK,
    [string]$OutDir = $env:LATIDDO_OUT,
    [string]$Python = $env:LATIDDO_PYTHON,
    [switch]$NoTests,
    [switch]$Fast
)
$ErrorActionPreference = "Stop"
$Boards = @{
    diy       = @{ name = "latiddo-proto";         symbol = "CONFIG_BOARD_TYPE_LATIDDO_PROTO" }
    waveshare = @{ name = "latiddo-waveshare-154"; symbol = "CONFIG_BOARD_TYPE_LATIDDO_WAVESHARE_154" }
}
$Checks = @("CONFIG_LANGUAGE_ES_ES=y", "CONFIG_ESPTOOLPY_FLASHSIZE_16MB=y", "CONFIG_USE_CUSTOM_WAKE_WORD=y",
            'CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="main/boards/latiddo-common/partitions_16m.csv"',
            "CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL=49152",  # 0.6.13: 48 KB, not 100
            "CONFIG_LWIP_MAX_SOCKETS=16")  # 0.6.16: 10 ran out with the portal, MQTT, the audio and a search

function Fail($msg) { Write-Host "ERROR: $msg" -ForegroundColor Red; exit 1 }
function Step($msg) { Write-Host "`n=== $msg" -ForegroundColor Cyan }

# No default paths: each one comes from its parameter or its environment variable
foreach ($need in @(@("IdfPath", "LATIDDO_IDF", "the ESP-IDF folder (with export.ps1)"),
                    @("WorkDir", "LATIDDO_WORK", "a folder for the build worktrees"),
                    @("OutDir", "LATIDDO_OUT", "a folder for the binaries"),
                    @("Python", "LATIDDO_PYTHON", "a python.exe with the ziglang package"))) {
    if (-not (Get-Variable -Name $need[0] -ValueOnly)) {
        Fail "missing -$($need[0]) (or the $($need[1]) environment variable): $($need[2])"
    }
}

$repo = (git -C $PSScriptRoot rev-parse --show-toplevel).Trim()
$sha = (git -C $repo rev-parse --verify "$Ref^{commit}").Trim()
if (-not $sha) { Fail "no commit $Ref" }
$short = $sha.Substring(0, 7)
if (git -C $repo status --porcelain --untracked-files=no) {
    Write-Host "Note: $repo has uncommitted changes; they are NOT built (only commit $short)." -ForegroundColor Yellow
}
if (-not (Test-Path "$IdfPath\export.ps1")) { Fail "no ESP-IDF in $IdfPath" }
# The ESP-IDF version in the binaries comes from `git describe`: 11 hex digits, as on the CI
# (a partial clone abbreviates to 10 and the app's idf_ver would differ)
if ((git -C $IdfPath config --get core.abbrev) -ne "11") { git -C $IdfPath config core.abbrev 11 }
$lock = Join-Path $repo "main\boards\latiddo-common\tools\pinned-dependencies.lock"
$out = Join-Path $OutDir $short
New-Item -ItemType Directory -Force $out, $WorkDir | Out-Null
$started = Get-Date
$summary = @()

# 0.6.32: what the configuration of a build worktree depends on (-Fast reuses it while it matches):
# the git blobs of those files, the names of the files under main/ (a new source needs CMake again),
# the ESP-IDF and the board
function ConfigStamp($wt, $boardName) {
    $files = @(git -C $wt ls-files -s -- "sdkconfig.defaults*" "main/boards/$boardName/config.json" `
                   "main/boards/latiddo-common/tools/pinned-dependencies.lock" "*CMakeLists.txt" "*idf_component.yml")
    $names = @(git -C $wt ls-files -- main)
    $text = (@("board $boardName", "idf $((git -C $IdfPath describe --tags --always).Trim())") + $files + $names) -join "`n"
    $bytes = [Text.Encoding]::UTF8.GetBytes($text)
    return ([BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash($bytes)) -replace "-", "").ToLower()
}

# ---------------------------------------------------------------- 1. PC unit tests
if ($Fast -and -not $NoTests) {
    Write-Host "-Fast: the PC tests are not run (run them before: build_local.ps1 without -Fast, or the test list)" -ForegroundColor Yellow
}
if (-not $NoTests -and -not $Fast) {
    Step "PC unit tests ($short)"
    $tests = Join-Path $WorkDir "tests"
    if (Test-Path $tests) { git -C $repo worktree remove --force $tests 2>$null; Remove-Item -Recurse -Force $tests -ErrorAction SilentlyContinue }
    git -C $repo worktree add --detach --force $tests $sha 2>&1 | Out-Null
    Push-Location "$tests\main\boards\latiddo-common\tests"
    $bin = Join-Path $out "tests"; New-Item -ItemType Directory -Force $bin | Out-Null
    $list = @(
        @("text_test", "text_test.cc ../latiddo_text.cc ../latiddo_end_mark.cc"),
        @("battery_test", "battery_test.cc ../latiddo_battery_level.cc ../latiddo_battery_log.cc"),
        @("info_test", "info_test.cc ../latiddo_info_data.cc ../latiddo_json.cc"),
        @("cc_core_test", "cc_core_test.cc"),
        @("claude_rules_test", "claude_rules_test.cc ../latiddo_claude_rules.cc"),
        @("claude_mirror_test", "claude_mirror_test.cc ../latiddo_claude_rules.cc"),
        @("habits_test", "habits_test.cc ../latiddo_habits_rules.cc ../latiddo_json.cc"),
        @("alarm_test", "alarm_test.cc ../latiddo_alarm_rules.cc ../latiddo_habits_rules.cc ../latiddo_json.cc"),
        @("textchat_test", "textchat_test.cc ../latiddo_textchat_rules.cc ../latiddo_end_mark.cc"),
        @("flight_test", "flight_test.cc ../latiddo_flight_rules.cc"),
        @("zones_test", "zones_test.cc ../latiddo_zones.cc"),
        @("menu_test", "menu_test.cc ../latiddo_menu.cc"),
        @("face_test", "face_test.cc"),
        @("ota_test", "ota_test.cc"),
        @("game_test", "game_test.cc"),
        @("limiter_test", "limiter_test.cc"),
        @("tones_test", "tones_test.cc ../latiddo_tones.cc"),
        @("report_test", "report_test.cc ../latiddo_report_rules.cc ../latiddo_json.cc"),
        @("shopping_test", "shopping_test.cc ../latiddo_shopping_rules.cc ../latiddo_json.cc"),
        @("websearch_test", "websearch_test.cc ../latiddo_websearch_rules.cc ../latiddo_json.cc"),
        @("server_test", "server_test.cc ../latiddo_server_rules.cc"),
        @("home_test", "home_test.cc ../latiddo_home_rules.cc ../latiddo_websearch_rules.cc ../latiddo_json.cc"),
        @("telegram_test", "telegram_test.cc ../latiddo_telegram_rules.cc ../latiddo_shopping_rules.cc ../latiddo_websearch_rules.cc ../latiddo_json.cc"),
        @("infos_test", "infos_test.cc"),
        @("wifi_setup_test", "wifi_setup_test.cc ../esp-wifi-connect/wifi_setup_rules.cc"),
        @("draw_test", "draw_test.cc ../latiddo_draw_rules.cc"),
        @("channel_test", "channel_test.cc"),
        @("replay_test", "replay_test.cc ../latiddo_textchat_rules.cc ../latiddo_end_mark.cc"),
        @("wake_test", "wake_test.cc"))
    $env:TZ = "UTC0"
    foreach ($t in $list) {
        $exe = Join-Path $bin "$($t[0]).exe"
        $srcs = $t[1] -split " "
        & $Python -m ziglang c++ -std=c++20 -Wall -Wextra -D_POSIX_THREAD_SAFE_FUNCTIONS -I.. @srcs -o $exe 2>&1 |
            Where-Object { $_ -match "error|warning" } | ForEach-Object { Write-Host $_ }
        if ($LASTEXITCODE -ne 0) { Pop-Location; Fail "$($t[0]) does not compile" }
        $res = & $exe 2>&1
        $last = ($res | Select-String -Pattern "checks?" | Select-Object -Last 1)
        if ($LASTEXITCODE -ne 0) { $res | Select-String "FAIL" | ForEach-Object { Write-Host $_ }; Pop-Location; Fail "$($t[0]) failed" }
        Write-Host ("  {0,-20} {1}" -f $t[0], $(if ($last) { $last.Line.Trim() } else { "ok" }))
        $summary += ("{0,-20} {1}" -f $t[0], $(if ($last) { $last.Line.Trim() } else { "ok" }))
    }
    Remove-Item Env:TZ
    Pop-Location
}

# ---------------------------------------------------------------- 2-3. the boards
$which = if ($Board -eq "both") { @("diy", "waveshare") } else { @($Board) }
foreach ($b in $which) {
    $p = $Boards[$b]
    $wt = Join-Path $WorkDir $b
    Step "$($p.name) at $short ($wt)"
    if (-not (Test-Path "$wt\.git")) {
        git -C $repo -c core.autocrlf=false worktree add --detach $wt $sha 2>&1 | Out-Null
    } else {
        git -C $wt checkout --detach --force $sha 2>&1 | Out-Null
    }
    # LF line endings, as on the CI (Linux): with core.autocrlf=true (Git for Windows) the text
    # files that go into the assets would get CRLF and the assets would differ. Only for this
    # build worktree (config.worktree); the other clones keep their settings.
    if ((git -C $wt config --worktree --get core.autocrlf 2>$null) -ne "false") {
        git -C $repo config extensions.worktreeConfig true
        git -C $wt config --worktree core.autocrlf false
        git -C $wt config --worktree core.eol lf
        git -C $wt rm -rq --cached . 2>&1 | Out-Null
        git -C $wt reset -q --hard $sha 2>&1 | Out-Null    # every file written again, with LF
        Write-Host "  (worktree switched to LF line endings: a full rebuild this time)"
    }
    Copy-Item $lock (Join-Path $wt "dependencies.lock") -Force
    # The portal page goes in the app as latiddo_portal_page.h, generated from portal/index.html:
    # generated again here on every build (deterministic, LF), so the app always carries the page of
    # this commit. If the committed header was out of date, say so: commit the new one.
    $page = "main/boards/latiddo-common/latiddo_portal_page.h"
    $env:PYTHONPATH = "$PSScriptRoot\lf_python"
    & $Python "$wt\main\boards\latiddo-common\tools\gen_portal.py" | ForEach-Object { Write-Host "  $_" }
    $genExit = $LASTEXITCODE
    # 0.6.30: the Wi-Fi setup page (192.168.4.1), the same way
    & $Python "$wt\main\boards\latiddo-common\tools\gen_wifi_setup.py" | ForEach-Object { Write-Host "  $_" }
    if ($LASTEXITCODE -ne 0) { $genExit = $LASTEXITCODE }
    Remove-Item Env:PYTHONPATH
    if ($genExit -ne 0) { Fail "$($p.name): gen_portal.py failed" }
    $pageNote = "portal page: as committed"
    git -C $wt diff --quiet -- $page "main/boards/latiddo-common/esp-wifi-connect/wifi_setup_page.h"
    if ($LASTEXITCODE -ne 0) {
        $pageNote = "portal page: REGENERATED (the committed latiddo_portal_page.h was out of date)"
        Write-Host "  WARNING: $page did not match portal/index.html in $short; built with the regenerated one. Commit it." -ForegroundColor Yellow
        $summary += "$($p.name): $pageNote"
    }
    # 0.6.31: the app's date and time (esp_app_desc, what the portal and the OTA show) are those of
    # the last time esp_app_desc.c was compiled; an incremental build does not compile it again, so
    # it kept an old date. Deleting its object compiles it now: the real date of this build.
    $appDesc = "$wt\build\esp-idf\esp_app_format\CMakeFiles\__idf_esp_app_format.dir\esp_app_desc.c.obj"
    if (Test-Path $appDesc) { Remove-Item $appDesc -Force }
    $t0 = Get-Date
    $stampFile = "$wt\build\latiddo-config.stamp"
    $stamp = ConfigStamp $wt $p.name
    $quick = $Fast -and (Test-Path $stampFile) -and ((Get-Content $stampFile -Raw).Trim() -eq $stamp) -and (Test-Path "$wt\build\build.ninja")
    if ($Fast -and -not $quick) {
        Write-Host "  -Fast: the configuration changed since the last full build of this worktree (or there is none): a full build this time" -ForegroundColor Yellow
    }
    if ($quick) {
        Write-Host "  -Fast: same configuration as the last full build: only idf.py build"
        $cmd = @"
`$ErrorActionPreference = 'Stop'
. '$IdfPath\export.ps1' | Out-Null
`$env:PYTHONPATH = '$PSScriptRoot\lf_python'
Set-Location '$wt'
idf.py build
exit `$LASTEXITCODE
"@
        pwsh -NoProfile -Command $cmd
        if ($LASTEXITCODE -ne 0) { Fail "$($p.name): build failed (log above)" }
        $mins = [math]::Round(((Get-Date) - $t0).TotalMinutes, 1)
        $sdk = Get-Content "$wt\sdkconfig"
        foreach ($opt in @("$($p.symbol)=y") + $Checks) {
            if ($sdk -notcontains $opt) { Fail "$($p.name): missing $opt in sdkconfig" }
        }
        $o = Join-Path $out "$b-fast"
        New-Item -ItemType Directory -Force $o | Out-Null
        Remove-Item "$o\*" -Force -ErrorAction SilentlyContinue
        Copy-Item "$wt\build\xiaozhi.bin" $o -Force
        $app = Get-Item "$o\xiaozhi.bin"
        $info = @("board: $($p.name)", "language: es-ES", "commit: $sha", "built: local, $(Get-Date -Format s), $mins min",
                  "build: FAST, only to test (not for publishing): flash xiaozhi.bin at 0x20000",
                  "ESP-IDF: $((git -C $IdfPath describe --tags --always).Trim())", $pageNote, "",
                  ("{0}  xiaozhi.bin  {1:N0} B" -f (Get-FileHash $app.FullName).Hash.ToLower(), $app.Length))
        $info | Set-Content -Encoding utf8 "$o\INFO.txt"
        $info | ForEach-Object { Write-Host $_ }
        $summary += ("{0,-22} FAST build in {1} min -> {2}" -f $p.name, $mins, $o)
        continue
    }
    # ESP-IDF's environment in a child process (export.ps1 changes PATH and IDF_* for the session)
    $cmd = @"
`$ErrorActionPreference = 'Stop'
. '$IdfPath\export.ps1' | Out-Null
# text files written by Python with LF, as on Linux (tools\lf_python\sitecustomize.py)
`$env:PYTHONPATH = '$PSScriptRoot\lf_python'
Set-Location '$wt'
python scripts/build.py $($p.name) --language es-ES --wake-word custom
if (`$LASTEXITCODE -ne 0) { exit `$LASTEXITCODE }
python main/boards/latiddo-common/tools/collect_licenses.py '$out\$b\licenses' | Out-Null
exit `$LASTEXITCODE
"@
    pwsh -NoProfile -Command $cmd
    if ($LASTEXITCODE -ne 0) { Fail "$($p.name): build failed (log above)" }
    $mins = [math]::Round(((Get-Date) - $t0).TotalMinutes, 1)
    $stamp | Set-Content -Encoding ascii $stampFile  # 0.6.32: -Fast reuses this configuration

    $sdk = Get-Content "$wt\sdkconfig"
    foreach ($opt in @("$($p.symbol)=y") + $Checks) {
        if ($sdk -notcontains $opt) { Fail "$($p.name): missing $opt in sdkconfig" }
    }
    $o = Join-Path $out $b
    New-Item -ItemType Directory -Force $o | Out-Null
    Copy-Item "$wt\build\merged-binary.bin", "$wt\build\xiaozhi.bin" $o -Force
    $cut = & $Python "$wt\main\boards\latiddo-common\tools\cut_firmware.py" "$o\merged-binary.bin" --xiaozhi "$o\xiaozhi.bin" --app "$o\app_0x20000.bin" 2>&1
    # 0.6.32: the «Hey Gigi» assets (the same app; only srmodels.bin and index.json change)
    $wake = & $Python "$wt\main\boards\latiddo-common\tools\make_wake_assets.py" --base "$wt\build\generated_assets.bin" `
        --sdkconfig "$wt\sdkconfig" --esp-sr-models "$wt\managed_components\espressif__esp-sr\model" `
        --out "$o\assets-heygigi.bin" 2>&1
    if ($LASTEXITCODE -ne 0) { $wake | ForEach-Object { Write-Host $_ }; Fail "$($p.name): make_wake_assets.py failed" }
    $cut = @($cut) + @($wake | Select-Object -Last 2)
    $info = @("board: $($p.name)", "language: es-ES", "commit: $sha", "built: local, $(Get-Date -Format s), $mins min",
              "ESP-IDF: $((git -C $IdfPath describe --tags --always).Trim())", $pageNote, "") + $cut + "" +
            (Get-ChildItem $o -Filter *.bin | ForEach-Object { "{0}  {1}  {2:N0} B" -f (Get-FileHash $_.FullName).Hash.ToLower(), $_.Name, $_.Length })
    $info | Set-Content -Encoding utf8 "$o\INFO.txt"
    $info | Select-Object -Last 12 | ForEach-Object { Write-Host $_ }
    $summary += ("{0,-22} built in {1} min -> {2}" -f $p.name, $mins, $o)
}

Step "Done: commit $short in $([math]::Round(((Get-Date) - $started).TotalMinutes, 1)) min"
$summary | ForEach-Object { Write-Host "  $_" }
Write-Host "  out: $out"
