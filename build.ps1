# PowerShell 7. Optional local signing via the Windows SDK.
param(
    [string]$Output,
    [ValidatePattern("^[0-9A-Fa-f]{40}$")][string]$Thumbprint,
    [string]$Archive
)
$ErrorActionPreference = "Stop"
$env:BLOOD_CPU = "generic"
if (!$Output) { $Output = Join-Path $PSScriptRoot "Tilewood.exe" }
$Output = [IO.Path]::GetFullPath($Output, (Get-Location).Path)
if (Test-Path -LiteralPath $Output) { throw "Choose a new output path: $Output" }
if ($Archive) {
    $Archive = [IO.Path]::GetFullPath($Archive, (Get-Location).Path)
    if (Test-Path -LiteralPath $Archive) { throw "Choose a new archive path: $Archive" }
    if ([IO.Path]::GetFileName($Output) -cne 'Tilewood.exe' -or [IO.Path]::GetExtension($Archive) -ne '.zip') {
        throw 'Portable packages require Tilewood.exe and a .zip destination.'
    }
}
Push-Location $PSScriptRoot
try {
    blood check --all-errors
    if ($LASTEXITCODE) { throw "check failed" }
    blood lint
    if ($LASTEXITCODE) { throw "lint failed" }
    blood test
    if ($LASTEXITCODE) { throw "tests failed" }
    blood test --release
    if ($LASTEXITCODE) { throw "release tests failed" }
    # Link the multi-size Explorer icon before optional signing.
    $rc = (Get-Command rc.exe -ErrorAction SilentlyContinue).Source
    if (!$rc) {
        $sdk = Get-ItemPropertyValue 'HKLM:\SOFTWARE\Microsoft\Windows Kits\Installed Roots' KitsRoot10
        $rc = Get-ChildItem "$sdk\bin\*\x64\rc.exe" | Sort-Object FullName -Descending |
            Select-Object -First 1 -ExpandProperty FullName
    }
    if (!$rc) { throw 'Install the Windows SDK resource compiler (rc.exe).' }
    $resource = Join-Path ([IO.Path]::GetTempPath()) ("tilewood-" + [guid]::NewGuid() + ".res")
    $savedLink = $env:LINK
    try {
        & $rc /nologo /fo $resource native/Tilewood.rc
        if ($LASTEXITCODE) { throw 'Icon compilation failed' }
        $env:LINK = '"' + $resource + '" ' + $savedLink
        blood build --release -o $Output
        if ($LASTEXITCODE) { throw "build failed" }
    } finally {
        $env:LINK = $savedLink
        if (Test-Path -LiteralPath $resource) { Remove-Item -LiteralPath $resource }
    }
    if ($Thumbprint) {
        $cert = Get-Item -LiteralPath "Cert:\CurrentUser\My\$Thumbprint"
        if (!$cert.HasPrivateKey -or $cert.NotAfter -lt [DateTime]::Now) { throw "No valid signing key" }
        signtool.exe sign /sha1 $Thumbprint /fd SHA256 $Output
        if ($LASTEXITCODE) { throw "signing failed" }
        signtool.exe verify /pa $Output
        if ($LASTEXITCODE) { throw "signature verification failed" }
    }
    if ($Archive) {
        Compress-Archive -LiteralPath $Output -DestinationPath $Archive -CompressionLevel Optimal
    }
    Get-FileHash -LiteralPath $Output -Algorithm SHA256
} finally { Pop-Location }
