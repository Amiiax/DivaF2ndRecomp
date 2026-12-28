# What the optional Vulkan renderer needs, in ext\vulkan: the Vulkan headers and
# glslang (it turns the game's shaders into SPIR-V), built with the private
# toolchain tools\Setup.ps1 downloaded. Then: set DIVA_VULKAN=1, build.cmd.
# Pinned commits (tags vulkan-sdk-1.4.370.0 and glslang's own known_good.json).
param([switch] $SourcesOnly)   # tools\Make-Android.ps1 builds them for the phone itself
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot -Parent
$Vk   = "$Root\ext\vulkan"
if (-not $SourcesOnly -and (Test-Path "$Vk\glslang-install\lib\cmake\glslang\glslang-config.cmake")) { 'ext\vulkan is ready.'; exit 0 }
if (-not (Test-Path "$Root\toolchain\path.txt")) { throw 'The build tools are missing: run tools\Setup.ps1 first.' }
$env:PATH = (Get-Content "$Root\toolchain\path.txt" -Raw -Encoding UTF8).Trim() + ";$Root\ext\python;$env:PATH"

function Invoke-Tool { param([string] $Exe, [string[]] $Arguments)
    $ErrorActionPreference = 'Continue'   # a warning on stderr is not a failure, even redirected
    & $Exe @Arguments
    if ($LASTEXITCODE) { throw "$Exe failed (exit code $LASTEXITCODE)" } }
function Get-Commit { param([string] $Repo, [string] $Commit, [string] $Dir)
    if ((Test-Path "$Dir\.git") -and ((git -C $Dir rev-parse HEAD) -eq $Commit)) { return }
    New-Item -ItemType Directory -Force $Dir | Out-Null
    Invoke-Tool git @('-C', $Dir, 'init', '-q')
    Invoke-Tool git @('-C', $Dir, 'fetch', '-q', '--depth', '1', "https://github.com/KhronosGroup/$Repo", $Commit)
    Invoke-Tool git @('-C', $Dir, 'checkout', '-q', '-f', 'FETCH_HEAD') }

Get-Commit 'Vulkan-Headers' 'ca4ece43971296ea761ab4d80425b2bdc142db71' "$Vk\Vulkan-Headers"
Get-Commit 'glslang'        'd1af4663be4afac702c852479b233a93272165b9' "$Vk\glslang"
Get-Commit 'SPIRV-Tools'    'bae21b0eccf2959ae63addd37723403a30eb1070' "$Vk\glslang\External\spirv-tools"
Get-Commit 'SPIRV-Headers'  'fb1379425b16e58dcbdda7be0f8604a7f5cdce78' "$Vk\glslang\External\spirv-tools\external\spirv-headers"

if ($SourcesOnly) { exit 0 }

Invoke-Tool cmake @('-S', "$Vk\glslang", '-B', "$Vk\glslang-build", '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
    '-DCMAKE_C_COMPILER=clang', '-DCMAKE_CXX_COMPILER=clang++', "-DCMAKE_INSTALL_PREFIX=$Vk\glslang-install",
    '-DBUILD_SHARED_LIBS=OFF', '-DENABLE_HLSL=ON', '-DENABLE_OPT=ON', '-DGLSLANG_TESTS=OFF', '-DBUILD_EXTERNAL=ON',
    '-DSPIRV_SKIP_TESTS=ON', '-DSPIRV_SKIP_EXECUTABLES=ON', "-DPython3_EXECUTABLE=$Root\ext\python\python.exe")
$jobs = [math]::Max(1, [Environment]::ProcessorCount - 4)
Invoke-Tool cmake @('--build', "$Vk\glslang-build", '-j', "$jobs")
Invoke-Tool cmake @('--install', "$Vk\glslang-build")
Remove-Item -Recurse -Force "$Vk\glslang-build"
'ext\vulkan is ready.'
