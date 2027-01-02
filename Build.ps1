param(
    [string]$Compiler = '',
    [string]$Destination = (Join-Path $PSScriptRoot 'bin'),
    [string]$Nvcc,
    [string]$NvrtcDll,
    [string]$CudaArch = 'compute_120',
    [string]$Python = 'python.exe',
    [ValidatePattern('^[a-zA-Z0-9_-]+$')]
    [string]$Arch = 'x86-64-v3',
    [switch]$UiOnly
)
$ErrorActionPreference = 'Stop'
if ($Nvcc -and $NvrtcDll) { throw 'Specify either -Nvcc or -NvrtcDll.' }

if ([string]::IsNullOrWhiteSpace($Compiler)) {
    $candidates = @()
    $cmd = Get-Command 'clang++.exe' -ErrorAction SilentlyContinue
    if ($cmd) { $candidates += $cmd.Source }
    $candidates += @(
        'C:\Users\jun88\Documents\Codex\2026-12-05\new-chat\work\llvm-mingw-20260616-ucrt-x86_64\bin\clang++.exe',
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

if (!$UiOnly) {
    $asio = Join-Path $Destination 'AurallisCoreDriver.dll'
    $exe = Join-Path $Destination 'AurallisCoreEngine.exe'

    Write-Output 'Building bin\AurallisCoreDriver.dll...'
    $virtual = Join-Path $Source 'virtual_asio.cpp'
    $exports = Join-Path $Source 'virtual_asio.def'
    & $Compiler @flags -shared $virtual $exports -o $asio -lole32 -luuid -lwinmm -lavrt
    if ($LASTEXITCODE) { throw 'Virtual ASIO build failed' }

    Write-Output 'Building bin\AurallisCoreEngine.exe...'
    $files = @('main.cpp','dr_flac_impl.cpp','amp_model.cpp','spatial_engine.cpp','dsp.cpp','modulation.cpp','trellis.cpp','fft_fir.cpp','nonuniform_fir.cpp','reference_fir.cpp','cuda_fir.cpp','native.cpp','wasapi.cpp','self_test.cpp') |
        ForEach-Object { Join-Path $Source $_ }
    $wide = New-TemporaryFile
    try {
        & $Compiler @flags -mavx512f -mavx512dq -mavx512vl -c (Join-Path $Source 'trellis_avx512.cpp') -o $wide.FullName
        if ($LASTEXITCODE) { throw 'AVX-512 trellis build failed' }
        & $Compiler @flags -municode @files -x none $wide.FullName -o $exe -lole32 -luuid -lmmdevapi -lavrt -ladvapi32 -lksuser -lmfplat -lmfreadwrite -lmfuuid
        if ($LASTEXITCODE) { throw 'Engine executable build failed' }
    } finally {
        Remove-Item -LiteralPath $wide.FullName
    }
    Copy-Item -LiteralPath $exe -Destination (Join-Path $Destination 'AurallisCore.exe') -Force

    $ddCl = Join-Path $Source 'nupols_fdl_dd.cl'
    if (Test-Path -LiteralPath $ddCl -PathType Leaf) {
        Write-Output 'Building bin\nupols_fdl_dd.ptx (106-bit Double-Double CUDA PTX)...'
        $ddPtx = Join-Path $Destination 'nupols_fdl_dd.ptx'
        & $Compiler -x cl --target=nvptx64-nvidia-cuda -march=sm_70 -Xclang -target-feature -Xclang +ptx70 -ffp-contract=off -O3 -S $ddCl -o $ddPtx
        if ($LASTEXITCODE) { throw '106-bit Double-Double CUDA PTX build failed' }
    }
}

Write-Output 'Building AurallisCore.exe (Native C++20 GPU UI: D3D11 / D2D1.1 / DirectWrite / DirectComposition)...'
$desktopDir = Join-Path $Source 'desktop'
$binDir = Split-Path -Parent $Compiler
$windres = Join-Path $binDir 'llvm-windres.exe'
if (!(Test-Path -LiteralPath $windres -PathType Leaf)) {
    $windres = Join-Path $binDir 'windres.exe'
}
$gui = Join-Path $PSScriptRoot 'AurallisCore.exe'
$resObj = Join-Path $PSScriptRoot 'app.res.o'

Push-Location $desktopDir
try {
    & $windres -i 'app.rc' -O coff -o $resObj
    if ($LASTEXITCODE) { throw 'Desktop UI resource compilation failed' }

    & $Compiler -std=c++20 -O3 "-march=$Arch" -Wall -Wextra -municode -mwindows -static `
        -D_WIN32_WINNT=0x0A00 `
        'main.cpp' $resObj -o $gui `
        -ld3d11 -ldxgi -ld2d1 -ldwrite -ldcomp -ldwmapi -lwindowscodecs `
        -lole32 -luuid -lshell32 -lcomdlg32 -luser32 -lgdi32 -ladvapi32 -lwinhttp -lbcrypt -lwinmm -limm32
    if ($LASTEXITCODE) { throw 'Desktop GPU UI build failed' }
} finally {
    Pop-Location
    if (Test-Path -LiteralPath $resObj) { Remove-Item -LiteralPath $resObj -Force }
}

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

$fi = Get-Item -LiteralPath $gui
Write-Output ("Build succeeded: AurallisCore.exe ({0:N0} bytes), bin\AurallisCoreEngine.exe, bin\AurallisCore.exe, bin\AurallisCoreDriver.dll" -f $fi.Length)
