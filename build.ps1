# PowerShell 7. Optional local signing via the Windows SDK.
param([string]$Output, [ValidatePattern("^[0-9A-Fa-f]{40}$")][string]$Thumbprint)
$ErrorActionPreference = "Stop"
$env:BLOOD_CPU = "generic"
if (!$Output) { $Output = Join-Path $PSScriptRoot "Tilewood.exe" }
$Output = [IO.Path]::GetFullPath($Output, (Get-Location).Path)
if (Test-Path -LiteralPath $Output) { throw "Choose a new output path: $Output" }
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
    blood build --release -o $Output
    if ($LASTEXITCODE) { throw "build failed" }
    if ($Thumbprint) {
        $cert = Get-Item -LiteralPath "Cert:\CurrentUser\My\$Thumbprint"
        if (!$cert.HasPrivateKey -or $cert.NotAfter -lt [DateTime]::Now) { throw "No valid signing key" }
        signtool.exe sign /sha1 $Thumbprint /fd SHA256 $Output
        if ($LASTEXITCODE) { throw "signing failed" }
        signtool.exe verify /pa $Output
        if ($LASTEXITCODE) { throw "signature verification failed" }
    }
    Get-FileHash -LiteralPath $Output -Algorithm SHA256
} finally { Pop-Location }
