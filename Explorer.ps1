# Optional. Per-user context menu only, never launched by Tilewood.
[CmdletBinding(SupportsShouldProcess)]
param([Parameter(Mandatory)][ValidateSet("Enable","Disable")][string]$Action)
$ErrorActionPreference = "Stop"
$exe = Join-Path $PSScriptRoot "Tilewood.exe"
if ($Action -eq "Enable" -and !(Test-Path -LiteralPath $exe -PathType Leaf)) {
    throw "Extract Explorer.ps1 next to Tilewood.exe first."
}
foreach ($kind in "Directory","Drive") {
    $key = "HKCU:\Software\Classes\$kind\shell\LoireLab.Tilewood"
    if (!$PSCmdlet.ShouldProcess($key, $Action)) { continue }
    if ($Action -eq "Disable") {
        if (Test-Path -LiteralPath $key) {
            $owner = (Get-Item -LiteralPath $key).GetValue("TilewoodOwner")
            if ($owner -ne $exe) { throw "This command belongs to another copy: $owner" }
            Remove-Item -LiteralPath $key -Recurse -Force
        }
        continue
    }
    if ((Test-Path -LiteralPath $key) -and (Get-Item -LiteralPath $key).GetValue("TilewoodOwner") -ne $exe) {
        throw "The command already exists. Disable it from the original portable directory."
    }
    $null = New-Item -Path "$key\command" -Force
    Set-Item -LiteralPath $key -Value "Open in Tilewood"
    Set-ItemProperty -LiteralPath $key -Name TilewoodOwner -Value $exe
    Set-ItemProperty -LiteralPath $key -Name Icon -Value ('"{0}",0' -f $exe)
    # Avoid a trailing backslash before the closing quote at drive roots.
    Set-Item -LiteralPath "$key\command" -Value ('"{0}" -d "%1\."' -f $exe)
}
