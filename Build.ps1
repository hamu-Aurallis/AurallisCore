param(
    [string]$Compiler = '',
    [string]$Destination = (Join-Path $PSScriptRoot 'bin'),
    [string]$Nvcc,
    [string]$NvrtcDll,
    [string]$CudaArch = 'compute_120',
    [string]$Python = 'python.exe',
    [ValidatePattern('^[a-zA-Z0-9_-]+$')]
    [string]$Arch = 'x86-64-v3',
    [string]$Csc = (Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe')
)
$ErrorActionPreference = 'Stop'
if ($Nvcc -and $NvrtcDll) { throw 'Specify either -Nvcc or -NvrtcDll.' }

if ([string]::IsNullOrWhiteSpace($Compiler)) {
    $candidates = @()
    $cmd = Get-Command 'clang++.exe' -ErrorAction SilentlyContinue
    if ($cmd) { $candidates += $cmd.Source }
    $candidates += @(
        'C:\llvm-mingw\bin\clang++.exe',
        (Join-Path $env:USERPROFILE 'scoop\apps\llvm-mingw\current\bin\clang++.exe')
    )
    foreach ($dir in @(
        (Get-ChildItem -Path 'C:\' -Filter 'llvm-mingw*' -Directory -ErrorAction SilentlyContinue),
        (Get-ChildItem -Path $env:USERPROFILE -Filter 'llvm-mingw*' -Directory -ErrorAction SilentlyContinue),
        (Get-ChildItem -Path (Split-Path $PSScriptRoot -Parent) -Filter 'llvm-mingw*' -Directory -ErrorAction SilentlyContinue)
    )) {
        if ($dir) { $candidates += (Join-Path $dir.FullName 'bin\clang++.exe') }
    }
    $Compiler = $candidates | Where-Object { $_ -and (Test-Path -LiteralPath $_ -PathType Leaf) } | Select-Object -First 1
    if (!$Compiler) {
        throw "clang++.exe (llvm-mingw x86_64 UCRT) was not found. Pass -Compiler 'C:\path\to\llvm-mingw\bin\clang++.exe' or add llvm-mingw\bin to PATH."
    }
}

Write-Output "Using C++ compiler: $Compiler (-march=$Arch)"
New-Item -ItemType Directory -Force -Path $Destination | Out-Null
$Source = Join-Path $PSScriptRoot 'src'
$Sdk = Join-Path $PSScriptRoot 'vendor\asio'
$flags = @('-std=c++20','-O3',"-march=$Arch",'-D_WIN32_WINNT=0x0A00',
           '-Wall','-Wextra','-static',"-I$Sdk")
$asio = Join-Path $Destination 'AurallisCoreDriver.dll'
$exe = Join-Path $Destination 'AurallisCoreEngine.exe'

$virtual = Join-Path $Source 'virtual_asio.cpp'
$exports = Join-Path $Source 'virtual_asio.def'
& $Compiler @flags -shared $virtual $exports -o $asio -lole32 -luuid -lwinmm -lavrt
if ($LASTEXITCODE) { throw 'Virtual ASIO build failed' }

$files = @('main.cpp','amp_model.cpp','dsp.cpp','modulation.cpp','trellis.cpp','fft_fir.cpp','nonuniform_fir.cpp','reference_fir.cpp','cuda_fir.cpp','native.cpp','wasapi.cpp','self_test.cpp') |
    ForEach-Object { Join-Path $Source $_ }
$wide = New-TemporaryFile
try {
    & $Compiler @flags -mavx512f -mavx512dq -mavx512vl -c (Join-Path $Source 'trellis_avx512.cpp') -o $wide.FullName
    if ($LASTEXITCODE) { throw 'AVX-512 trellis build failed' }
    & $Compiler @flags -municode @files -x none $wide.FullName -o $exe -lole32 -luuid -lmmdevapi -lavrt -ladvapi32 -lksuser -lmfplat -lmfreadwrite -lmfuuid
    if ($LASTEXITCODE) { throw 'Bridge executable build failed' }
} finally {
    Remove-Item -LiteralPath $wide.FullName
}
Copy-Item -LiteralPath $exe -Destination (Join-Path $Destination 'AurallisCore.exe') -Force

$desktop = Join-Path $Source 'desktop'
$manifest = Join-Path $desktop 'app.manifest'
$icon = Join-Path $desktop 'aurallis.ico'
$gui = Join-Path $PSScriptRoot 'AurallisCore.exe'
$guiSources = @('Strings.cs','DspConfig.cs','Updater.cs','Engine.cs','ThemeControls.cs','TubeAmpPanel.cs','PeqDspPanel.cs','AudioTagReader.cs','PlayerPanel.cs','SettingsDialog.cs','BridgeWindow.cs') | ForEach-Object { Join-Path $desktop $_ }
$cscArgs = @('/nologo','/warn:4','/target:winexe','/platform:x64','/optimize+','/codepage:65001',"/win32manifest:$manifest","/out:$gui",'/r:System.Windows.Forms.dll','/r:System.Drawing.dll')
if (Test-Path -LiteralPath $icon) { $cscArgs += "/win32icon:$icon" }
& $Csc @cscArgs @guiSources
if ($LASTEXITCODE) { throw 'Desktop settings build failed' }

if ($Nvcc -or $NvrtcDll) {
    foreach ($name in @('polyphase','nupols_fdl')) {
        $kernel = Join-Path $Source "$name.cu"
        $ptx = Join-Path $Destination "$name.ptx"
        if ($Nvcc) {
            & $Nvcc --ptx "--gpu-architecture=$CudaArch" --std=c++17 $kernel -o $ptx
        } else {
            & $Python (Join-Path $PSScriptRoot 'tools/compile_ptx.py') $NvrtcDll $kernel $ptx --arch $CudaArch
        }
        if ($LASTEXITCODE) { throw "CUDA PTX build failed: $name" }
    }
}
Write-Output 'Build succeeded: AurallisCore.exe, bin\AurallisCoreEngine.exe, bin\AurallisCore.exe, bin\AurallisCoreDriver.dll'
