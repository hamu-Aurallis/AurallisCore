param([switch]$Unregister)
$ErrorActionPreference = 'Stop'
$name = 'Aurallis Core'
$clsid = '{E38DA906-2501-4060-936C-2FE87A706EC1}'
$class = "SOFTWARE\Classes\CLSID\$clsid"
$asio = "SOFTWARE\ASIO\$name"
$dll = Join-Path $PSScriptRoot 'bin\AurallisCoreDriver.dll'
$identity = [Security.Principal.WindowsIdentity]::GetCurrent()
$principal = [Security.Principal.WindowsPrincipal]::new($identity)
if (!$principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    throw 'Run this script in an Administrator PowerShell.'
}
$registry = [Microsoft.Win32.RegistryKey]::OpenBaseKey('LocalMachine','Registry64')
try {
    $existingAsio = $registry.OpenSubKey($asio)
    if ($existingAsio) {
        try {
            if ($existingAsio.GetValue('CLSID') -ne $clsid) {
                throw 'An unrelated driver already uses the name Aurallis Core.'
            }
        } finally { $existingAsio.Dispose() }
    }
    $existingClass = $registry.OpenSubKey($class)
    if ($existingClass) {
        try {
            if ($existingClass.GetValue('') -ne $name) {
                throw 'The COM identifier is already registered by a different class.'
            }
        } finally { $existingClass.Dispose() }
    }
    if ($Unregister) {
        $registry.DeleteSubKeyTree($asio, $false)
        $registry.DeleteSubKeyTree($class, $false)
        Write-Output 'Aurallis Core virtual driver was unregistered.'
        return
    }
    if (!(Test-Path -LiteralPath $dll -PathType Leaf)) {
        throw 'Cannot find bin\AurallisCoreDriver.dll.'
    }
    $com = $registry.CreateSubKey($class)
    try {
        $com.SetValue('', $name)
        $server = $com.CreateSubKey('InprocServer32')
        try {
            $server.SetValue('', (Resolve-Path -LiteralPath $dll).Path)
            $server.SetValue('ThreadingModel', 'Both')
        } finally { $server.Dispose() }
    } finally { $com.Dispose() }
    $entry = $registry.CreateSubKey($asio)
    try {
        $entry.SetValue('CLSID', $clsid)
        $entry.SetValue('Description', $name)
    } finally { $entry.Dispose() }
    Write-Output 'Aurallis Core virtual driver is registered for 64-bit players.'
} finally { $registry.Dispose() }
