# PowerShell 7. Build both versions outside the working tree.
param([Parameter(Mandatory)][string]$Path, [ValidateSet('v0.1.0','v0.2.0','v1.0.0','v1.1.0')][string]$Baseline='v1.1.0', [ValidateRange(1,50)][int]$Runs=6)
$ErrorActionPreference='Stop'
$target = (Resolve-Path -LiteralPath $Path).Path
$work = Join-Path ([IO.Path]::GetTempPath()) ("tilewood-bench-" + [guid]::NewGuid().ToString("N"))
$null = New-Item -ItemType Directory -Path $work
$env:BLOOD_CPU='generic'
$driver = @"
namespace tilewood
pub fn main() needs { std.sys.Env, std.sys.Stdio } fails { std.sys.IoError } {
    provide { SERVICES } {
        let args = std.os.args()
        let start = std.perf.now_ns()
        let tree = scan(args[0])
        let scanned = std.perf.now_ns()
        COMPUTE
        let filtered = std.perf.now_ns()
        let chart = DRAW
        let done = std.perf.now_ns()
        let digest = std.hash.Xxh64.new(0)
        for d in tree.dirs {
            digest.update(d.path)
            digest.update("\0")
            for item in d.items {
                digest.update(item.name)
                digest.update("\0`${item.size}:`${item.child}\0")
            }
        }
        let summary = "`${tree.dirs[0].files},`${tree.dirs[0].bytes},`${tree.skipped},`${digest.finish()},`${chart.tiles.len()}"
        std.sys.Stdio.write_out("`$summary,`${(scanned-start)/1000},`${(filtered-scanned)/1000},`${(done-filtered)/1000}")?
    }
}
"@
git -C $PSScriptRoot archive --format=zip -o "$work/base.zip" $Baseline
if ($LASTEXITCODE) { throw "Missing baseline tag $Baseline" }
Expand-Archive "$work/base.zip" "$work/base"
$null = New-Item -ItemType Directory "$work/current"
Copy-Item "$PSScriptRoot/*.blood","$PSScriptRoot/*.c","$PSScriptRoot/*.h" "$work/current"
foreach ($name in 'base','current') {
    Push-Location "$work/$name"
    try {
        $src = if ($name -eq 'base' -and $Baseline -eq 'v0.1.0') {
            $driver.Replace('SERVICES','Disk').Replace('COMPUTE','filter(mut tree, "", 0)').Replace('DRAW','render(tree, 0, 814, 499)')
        } else {
            $driver.Replace('SERVICES','Disk, Progress, std.tasks.PoolTasks').Replace('COMPUTE','apply(mut tree, "", Options {})').Replace('DRAW','render(tree, 0, 814, 499, Options {})')
        }
        Set-Content main.blood $src
        (Get-Content package.blood) | Where-Object { $_ -notmatch 'ld_flags' } | Set-Content package.blood
        blood build --release -o scan.exe | Out-Host
        if ($LASTEXITCODE) { throw "Build failed" }
    } finally { Pop-Location }
}
$first = $null
for ($i=0; $i -le $Runs; $i++) {
    $order = if ($i % 2) { 'current','base' } else { 'base','current' }
    foreach ($name in $order) {
        $result = & "$work/$name/scan.exe" $target
        if ($LASTEXITCODE -or !$result) { throw "Run failed" }
        $row = $result | ConvertFrom-Csv -Header files,bytes,skipped,digest,tiles,scan_us,filter_us,render_us
        if (!$first) { $first=$row.digest }
        if ($row.digest -ne $first) { Write-Warning "Tree changed at round $i ($name)" }
        if ($i) { $row | Select-Object @{n='run';e={$i}},@{n='build';e={$name}},* }
    }
}
