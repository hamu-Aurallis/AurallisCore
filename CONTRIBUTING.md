# Contributing to Aurallis Core

Contributions, DAC compatibility reports, GPU backend improvements, and DSP research are very welcome!

## Development Environment

- **OS**: Windows 10 / 11 (x64)
- **C++20 Compiler**: [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) (x86_64 UCRT, Clang 17+)
- **C# Compiler**: .NET Framework 4.8 `csc.exe` (included in Windows; keep desktop UI code strictly **C# 5.0 compatible** so anyone can build without Visual Studio!)

## Building

```powershell
powershell -ExecutionPolicy Bypass -File .\Build.ps1
```

If `clang++.exe` is not on your `PATH`, pass `-Compiler`:

```powershell
powershell -ExecutionPolicy Bypass -File .\Build.ps1 -Compiler "C:\llvm-mingw\bin\clang++.exe"
```

## Verification Checklist Before Opening a PR

Please run the built-in test suite (while audio conversion is stopped):

```powershell
# 1. Core DSP, filter catalogue, modulator parity & DoP framing
.\bin\AurallisCoreEngine.exe --dsp-test

# 2. GPU FP64 FDL parity against CPU (if an FP64 GPU is available)
.\bin\AurallisCoreEngine.exe --test-gpu-fdl
.\bin\AurallisCoreEngine.exe --test-gpu-fdl --gpu-device opencl

# 3. Full digital audit (when changing modulators or filters)
.\bin\AurallisCoreEngine.exe --audit
```

- Ensure `Build.ps1` compiles with **0 warnings and 0 errors** (`-Wall -Wextra`).
- Ensure any new UI text uses `L10n.T(ja, en)` so both Japanese and English stay complete.
- Never include proprietary third-party code or reverse-engineered filter coefficients. All contributions are licensed under **GPLv3**.
