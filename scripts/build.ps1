param(
	[Parameter(Mandatory = $true)][string]$FFmpegRoot,
	[Parameter(Mandatory = $true)][string]$QtRoot,
	[Parameter(Mandatory = $true)][string]$BuildDirectory,
	[ValidateSet('Release', 'Debug')][string]$Configuration = 'Release',
	[string]$CMake = 'cmake',
	[string]$AiRoot = ''
)
$ErrorActionPreference = 'Stop'
$sourceDirectory = Split-Path $PSScriptRoot -Parent
& $CMake -S $sourceDirectory -B $BuildDirectory -G 'Visual Studio 17 2022' -A x64 -T host=x64 `
	"-DFFMPEG_ROOT=$FFmpegRoot" "-DCMAKE_PREFIX_PATH=$QtRoot/share/cmake" "-DQT_RUNTIME_DIR=$QtRoot/bin" "-DREC_AI_ROOT=$AiRoot"
if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed' }
& $CMake --build $BuildDirectory --config $Configuration --parallel 4
if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
$ctest = Join-Path (Split-Path (Get-Command $CMake).Source -Parent) 'ctest.exe'
& $ctest --test-dir $BuildDirectory -C $Configuration --output-on-failure
if ($LASTEXITCODE -ne 0) { throw 'Verification failed' }
