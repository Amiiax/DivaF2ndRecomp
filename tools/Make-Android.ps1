# Make the Android version from the game already set up on this PC, and put it on a phone.
#
#   powershell -ExecutionPolicy Bypass -File tools\Make-Android.ps1 [-Install] [-Saves] [-Abi x86_64]
#
#   -Install  copies the app and your game to the phone plugged in by USB. On the phone:
#             Settings > About phone > tap "Build number" 7 times, then Developer options >
#             USB debugging, and accept this PC when the phone asks. Run it again after a
#             change: only what is new is copied.
#   -Saves    also copies your saves (they replace the phone's).
#   -Abi      arm64-v8a for phones (the default), x86_64 for Google's emulator.
#
# The app is out\DivaF2nd-<Abi>.apk. It holds the game's own code: it is for your own
# devices, do not share it. Needs Android 10, Vulkan 1.1 and about 6 GB on the
# phone (more with DLC).
# Without USB debugging: open the .apk on the phone, start the app once, then copy the
# folders "game" and "shaders" to Android\media\org.divaf2nd on it.
#
# Everything is private to ext\android (about 5 GB); deleting that folder removes it, and
# with it key.jks, the key your next app must be signed with to update this one: keep it.
# Google's tools come from Google, under its terms: https://developer.android.com/studio/terms
param([switch] $Install, [switch] $Saves, [ValidateSet('arm64-v8a', 'x86_64')] [string] $Abi = 'arm64-v8a')
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
try { (Get-Process -Id $PID).PriorityClass = 'BelowNormal' } catch { }
$Root = Split-Path $PSScriptRoot -Parent
Set-Location $Root
$A = "$Root\ext\android"; $Sdk = "$A\sdk"; $Out = "$A\out-$Abi"; $App = 'org.divaf2nd'

function Step($text) { Write-Host "`n== $text" -ForegroundColor Cyan }
function Fail($text) { Write-Host "ERROR: $text" -ForegroundColor Red; exit 1 }
function Invoke-Tool { param([string] $Exe, [string[]] $Arguments, [switch] $Quiet)
    $ErrorActionPreference = 'Continue'   # a warning on stderr is not a failure
    if ($Quiet) { & $Exe @Arguments | Out-Null } else { & $Exe @Arguments }
    if ($LASTEXITCODE) { Fail "$(Split-Path $Exe -Leaf) failed (exit code $LASTEXITCODE)" } }

foreach ($f in 'toolchain\path.txt', 'ext\python\python.exe', 'port\recompiled\ppu_recomp.h', 'game\PS3_GAME\USRDIR\EBOOT.elf') {
    if (-not (Test-Path "$Root\$f")) { Fail "$f is missing: build the game for this PC first (tools\Setup.ps1, build.cmd)." } }
$env:PATH = (Get-Content "$Root\toolchain\path.txt" -Raw -Encoding UTF8).Trim() + ";$Root\ext\python;$env:PATH"

# ---------------------------------------------------------------------------
Step '1/5 Android tools (Google''s NDK and SDK, a private Java, SDL2, FFmpeg)'
$G = 'https://dl.google.com/android/repository'; $Ff = '8.1.2-1.5.14'
$FfArch = @{ 'arm64-v8a' = 'arm64'; 'x86_64' = 'x86_64' }[$Abi]
$FfSha = @{ 'arm64-v8a' = '763bb56cd8a72140053312e73c1b30edc952d1d884a580fcc8f6eca18e838667'; 'x86_64' = '6194a88faaa4c00d7c86cdfc93e45d81745ffb7072dc1d7879b7d49119611d10' }[$Abi]
# Url, hash (SHA-1 for Google's, as its repository gives it), folder in ext\android, folder in the archive, what to unpack.
$tools = @(
    @("$G/android-ndk-r28c-windows.zip", '086bba43ff2f5eb0e387b15c8278bb4e0d89ba1d', 'ndk', 'android-ndk-r28c', ''),
    @("$G/build-tools_r36.1_windows.zip", '95f048ae758dad90617975fe3f787f038b03338c', 'sdk\build-tools\36.1.0', 'android-16', ''),
    @("$G/platform-35_r02.zip", '0bb560a90a7a2cbd0dd8348224d518b638fe7949', 'sdk\platforms\android-35', 'android-35', ''),
    @("$G/platform-tools_r37.0.3-win.zip", '7fea85bc18d0480bc81d3603952d666f49496e5a', 'sdk\platform-tools', 'platform-tools', ''),
    @('https://github.com/adoptium/temurin17-binaries/releases/download/jdk-17.0.21.1%2B2/OpenJDK17U-jdk_x64_windows_hotspot_17.0.21.1_2.zip',
      'eafba0944f777abdc74d5aad16049c9b5a1275b6ce99e2939ba9f7f3e6f08c87', 'jdk', 'jdk-17*', ''),
    @('https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-2.32.10.zip', '12b2dc2eb8f2836100a7916b5d394a0c82f1f7e32693f95f98305403af242f08', 'sdl', 'SDL2-2.32.10', ''),
    @('https://ffmpeg.org/releases/ffmpeg-8.1.2.tar.xz', '464beb5e7bf0c311e68b45ae2f04e9cc2af88851abb4082231742a74d97b524c', 'ffmpeg-include', 'ffmpeg-8.1.2', 'ffmpeg-8.1.2\libav*\*.h'),
    @("https://repo1.maven.org/maven2/org/bytedeco/ffmpeg/$Ff/ffmpeg-$Ff-android-$FfArch.jar", $FfSha, "ffmpeg-$Abi", 'lib', "lib\$Abi\lib*.so")
)
foreach ($t in $tools) {
    $url, $hash, $dir, $inside, $only = $t
    $to = "$A\$dir"
    if ((Test-Path "$to\.ready") -and (Get-Content "$to\.ready" -Raw).Trim() -eq $hash) { continue }
    $name = Split-Path $url -Leaf
    Write-Host "   $name"
    $tmp = "$A\tmp"
    if (Test-Path $tmp) { Remove-Item -Recurse -Force $tmp }
    New-Item -ItemType Directory -Force $tmp | Out-Null
    $file = "$tmp\$($name -replace '\.jar$', '.zip')"
    Invoke-Tool "$env:SystemRoot\System32\curl.exe" @('-fsSL', '--retry', '3', '--retry-all-errors', '-C', '-', '-o', $file, $url)
    $kind = if ($hash.Length -eq 40) { 'SHA1' } else { 'SHA256' }
    if ((Get-FileHash $file -Algorithm $kind).Hash -ine $hash) { Fail "$name is not the expected file: run this again" }
    $what = @($only | Where-Object { $_ })
    if ($file -match '\.tar\.') {          # two layers: the .tar first
        Invoke-Tool 7z @('x', $file, "-o$tmp", '-y') -Quiet
        $file = $file -replace '\.(gz|xz)$', ''
    }
    Invoke-Tool 7z (@('x', $file, "-o$tmp\x", '-y') + $what) -Quiet
    if (Test-Path $to) { Remove-Item -Recurse -Force $to }
    New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null
    Move-Item (Get-Item "$tmp\x\$inside").FullName $to
    Set-Content "$to\.ready" $hash -Encoding ASCII
    Remove-Item -Recurse -Force $tmp
}
# configure writes this one; both kinds of phones are the same here.
$conf = "$A\ffmpeg-include\libavutil\avconfig.h"
if (-not (Test-Path $conf)) { Set-Content $conf "#define AV_HAVE_BIGENDIAN 0`n#define AV_HAVE_FAST_UNALIGNED 1" -Encoding ASCII }
Invoke-Tool powershell @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "$PSScriptRoot\Get-Vulkan.ps1", '-SourcesOnly')

# ---------------------------------------------------------------------------
# One compiler per 5 GB of free memory (the biggest file takes 4.8), and some of the PC left to its user.
$free = (Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory / 5MB
$jobs = [string][math]::Max(1, [math]::Min([math]::Floor($free), [Environment]::ProcessorCount - 4))
if ($env:BUILD_JOBS) { $jobs = $env:BUILD_JOBS }
$common = @('-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', "-DCMAKE_TOOLCHAIN_FILE=$A\ndk\build\cmake\android.toolchain.cmake", "-DANDROID_ABI=$Abi",
            '-DANDROID_PLATFORM=android-29', '-DANDROID_STL=c++_shared', "-DPython3_EXECUTABLE=$Root\ext\python\python.exe") -replace '\\', '/'
function Build-Part([string] $name, [string] $source, [string[]] $options, [string] $target) {
    $b = "$A\b-$Abi\$name"
    Invoke-Tool cmake (@('-S', $source, '-B', $b) + $common + ($options -replace '\\', '/')) -Quiet
    Invoke-Tool cmake @('--build', $b, '-j', $jobs, '--target', $target) }

Step "2/5 SDL2 and glslang for Android ($jobs jobs)"
if (-not (Test-Path "$Out\lib\libSDL2.so")) {
    Build-Part 'sdl' "$A\sdl" @("-DCMAKE_INSTALL_PREFIX=$Out", '-DSDL_STATIC=OFF', '-DSDL_TEST=OFF') 'install' }
if (-not (Test-Path "$Out\lib\cmake\glslang\glslang-config.cmake")) {
    Build-Part 'glslang' "$Root\ext\vulkan\glslang" @("-DCMAKE_INSTALL_PREFIX=$Out", '-DBUILD_SHARED_LIBS=OFF', '-DENABLE_HLSL=ON', '-DENABLE_OPT=ON',
        '-DGLSLANG_TESTS=OFF', '-DENABLE_GLSLANG_BINARIES=OFF', '-DBUILD_EXTERNAL=ON', '-DSPIRV_SKIP_TESTS=ON', '-DSPIRV_SKIP_EXECUTABLES=ON') 'install' }

Step "3/5 The game for Android ($jobs jobs; about 20 minutes the first time)"
Build-Part 'game' "$Root\port" @("-DPS3RECOMP_DIR=$Root\ext\ps3recomp", "-DRECOMP_DIR=$Root\port\recompiled", '-DPORT_SPU_INPUTS=',
    '-DPS3RECOMP_FFMPEG_RUNTIME=ON', "-DPS3RECOMP_FFMPEG_INCLUDE_DIR=$A\ffmpeg-include", '-DPS3RECOMP_RSX_VULKAN=ON',
    "-DPS3RECOMP_VULKAN_INCLUDE_DIR=$Root\ext\vulkan\Vulkan-Headers\include", "-DSDL2_DIR=$Out\lib\cmake\SDL2", "-Dglslang_DIR=$Out\lib\cmake\glslang",
    "-DCMAKE_FIND_ROOT_PATH=$Out") 'MyGameRecomp'

# ---------------------------------------------------------------------------
Step '4/5 The app'
$env:JAVA_HOME = "$A\jdk"
$java = "$A\jdk\bin"; $bt = "$Sdk\build-tools\36.1.0"; $jar = "$Sdk\platforms\android-35\android.jar"
$ndk = "$A\ndk\toolchains\llvm\prebuilt\windows-x86_64"; $w = "$A\apk-$Abi"
$apk = "$Root\out\DivaF2nd-$Abi.apk"
if (Test-Path $w) { Remove-Item -Recurse -Force $w }
foreach ($d in "$w\res\mipmap-xxxhdpi", "$w\classes", "$w\files\lib\$Abi", "$Root\out") { New-Item -ItemType Directory -Force $d | Out-Null }
$version = [regex]::Match((Get-Content "$Root\port\app.rc" -Raw), 'FILEVERSION\s+(\d+),(\d+),(\d+)').Groups[1..3] | ForEach-Object { [int]$_.Value }
Copy-Item "$Root\assets\icon.png" "$w\res\mipmap-xxxhdpi\icon.png"
Invoke-Tool "$bt\aapt2.exe" @('compile', '--dir', "$w\res", '-o', "$w\res.zip")
Invoke-Tool "$bt\aapt2.exe" @('link', '-o', "$w\base.apk", '-I', $jar, '--manifest', "$Root\android\AndroidManifest.xml", '--min-sdk-version', '29', '--target-sdk-version', '34',
    '--version-code', "$($version[0] * 10000 + $version[1] * 100 + $version[2])", '--version-name', ($version -join '.'), "$w\res.zip")
$sources = @(Get-ChildItem "$A\sdl\android-project\app\src\main\java\org\libsdl\app\*.java", "$Root\android\java\org\divaf2nd\*.java" | ForEach-Object { $_.FullName })
Invoke-Tool "$java\javac.exe" (@('-encoding', 'UTF-8', '-nowarn', '-Xlint:none', '--release', '11', '-cp', $jar, '-d', "$w\classes") + $sources)
Invoke-Tool "$java\jar.exe" @('cf', "$w\classes.jar", '-C', "$w\classes", '.')
Invoke-Tool "$java\java.exe" @('-cp', "$bt\lib\d8.jar", 'com.android.tools.r8.D8', '--release', '--min-api', '29', '--lib', $jar, '--output', "$w\files", "$w\classes.jar")
$triple = @{ 'arm64-v8a' = 'aarch64-linux-android'; 'x86_64' = 'x86_64-linux-android' }[$Abi]
$libs = @{ 'libmain.so' = "$A\b-$Abi\game\libMyGameRecomp.so"; 'libSDL2.so' = "$Out\lib\libSDL2.so"; 'libc++_shared.so' = "$ndk\sysroot\usr\lib\$triple\libc++_shared.so" }
foreach ($l in 'avcodec', 'avutil', 'swresample') { $libs["lib$l.so"] = "$A\ffmpeg-$Abi\$Abi\lib$l.so" }
foreach ($l in $libs.Keys) { Invoke-Tool "$ndk\bin\llvm-strip.exe" @('--strip-unneeded', '-o', "$w\files\lib\$Abi\$l", $libs[$l]) }
Copy-Item "$Root\LICENSE", "$Root\THIRD_PARTY_NOTICES.md" "$w\files"
Push-Location "$w\files"               # stored, not packed: the phone loads the libraries straight from the file
Invoke-Tool 7z @('a', '-tzip', '-mx0', "$w\base.apk", '*') -Quiet
Pop-Location
Invoke-Tool "$bt\zipalign.exe" @('-f', '-P', '16', '4', "$w\base.apk", "$w\aligned.apk")
# Your own key, made once: a phone only updates an app signed with the same one.
if (-not (Test-Path "$A\key.jks")) {
    Invoke-Tool "$java\keytool.exe" @('-genkeypair', '-keystore', "$A\key.jks", '-storepass', 'divaf2nd', '-alias', 'k', '-keyalg', 'RSA', '-keysize', '2048', '-validity', '10000', '-dname', 'CN=DivaF2nd') }
Invoke-Tool "$java\java.exe" @('-jar', "$bt\lib\apksigner.jar", 'sign', '--v4-signing-enabled', 'false', '--ks', "$A\key.jks", '--ks-pass', 'pass:divaf2nd', '--out', $apk, "$w\aligned.apk")
Remove-Item -Recurse -Force $w
Write-Host "   $apk"

# ---------------------------------------------------------------------------
if (-not $Install) { Write-Host "`nReady. Plug the phone in and run this again with -Install, or see the top of this file."; exit 0 }
Step '5/5 The phone'
$adb = "$Sdk\platform-tools\adb.exe"; $home_ = "/sdcard/Android/media/$App"
$state = (& $adb get-state) -join ''
if ($state -ne 'device') { Fail 'no phone found (or several): plug one in, turn USB debugging on, and accept this PC on its screen.' }
Invoke-Tool $adb @('install', '-r', $apk)
# game\game: the DLC. The mods' .cache is made again on the phone.
$copy = @('game\PS3_GAME', 'game\game', 'shadercache\spirv', 'music', 'edits')
if ($Saves) { $copy += 'gamedata' }
if (Test-Path "$Root\mods") { $copy += Get-ChildItem "$Root\mods" -Directory | Where-Object { $_.Name -ne '.cache' } | ForEach-Object { "mods\$($_.Name)" } }
$copy = @($copy | Where-Object { Test-Path "$Root\$_" })
$need = ($copy | ForEach-Object { Get-ChildItem "$Root\$_" -Recurse -File -Force } | Measure-Object Length -Sum).Sum / 1GB
$there = [double]((& $adb shell "mkdir -p $home_; du -sk $home_") -split '\s+')[0] / 1MB
$room = [double](((& $adb shell "df -k $home_") | Select-Object -Last 1) -split '\s+')[3] / 1MB
if ($need - $there + 0.3 -gt $room) { Fail ('the phone has {0:N1} GB free, the game needs {1:N1} more.' -f $room, ($need - $there + 0.3)) }
# The game prepares these behind its first menus, so that no song stutters.
$shaders = "$Root\shaders"
if (-not (Test-Path $shaders)) {
    $shaders = "$A\shaders"
    if (-not (Test-Path $shaders)) { Invoke-Tool python @("$PSScriptRoot\extract_shaders.py", "$Root\game\PS3_GAME\USRDIR\rom\shader_ps3.farc", $shaders) -Quiet }
}
Write-Host '   shaders'
Invoke-Tool $adb @('push', '--sync', $shaders, "$home_/")
foreach ($c in $copy) {                # --sync: only what the phone lacks or has an older copy of
    $to = "$home_/" + ((Split-Path $c) -replace '\\', '/')
    Write-Host "   $c"
    Invoke-Tool $adb @('shell', "mkdir -p '$to'")
    Invoke-Tool $adb @('push', '--sync', "$Root\$c", $to)
}
Write-Host "`nReady: start DIVA F 2nd on the phone."
