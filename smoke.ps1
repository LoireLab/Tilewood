# Real NTFS and WIC checks in an isolated disposable directory. No user files as inputs.
$ErrorActionPreference = 'Stop'
$env:BLOOD_CPU = 'generic'
$work = Join-Path ([IO.Path]::GetTempPath()) ("tilewood-smoke-" + [guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory $work
Push-Location $work
try {
    Copy-Item "$PSScriptRoot/*.blood","$PSScriptRoot/*.h","$PSScriptRoot/*.c" .
    $null = New-Item -ItemType Directory 'input'
    $root = (Get-Item -LiteralPath 'input').FullName
    $bytes = [byte[]]::new(32768)
    [IO.File]::WriteAllBytes("$root\А.txt",$bytes)
    [IO.File]::WriteAllBytes("$root\B.txt",$bytes)
    $null = New-Item -ItemType HardLink -Path "$root\alias.txt" -Target "$root\B.txt"
    # Same size and identical first and last 4 KiB, one different byte in the middle.
    $bytes[16000]=1
    [IO.File]::WriteAllBytes("$root\C.txt",$bytes)
    Set-Content main.blood @"
namespace tilewood
pub fn main() -> u8 needs { std.sys.Env } {
    provide { Win, IO, Disk, Progress, std.tasks.PoolTasks } {
        if Win.init()==0 { return 1 }
        let args=std.os.args()
        let t=scan(args[0])
        apply(mut t,"",Options {})
        if t.dirs[0].files!=4 || t.dirs[0].bytes!=131072 { return 2 }
        let group=copies(t,0,false)
        if group.sets!=1 || group.rows.len()!=2 || group.skipped!=0 { return 3 }
        if !measure(mut t) || t.unknown!=0 { return 4 }
        t.metric=1
        apply(mut t,"",Options {})
        let full=t.dirs[0].bytes
        t.metric=2
        apply(mut t,"",Options {})
        if full==0 || t.dirs[0].bytes*4!=full*3 { return 5 }
        let b=pack_tree(t)
        let saved=unpack(b.view_of()) ?? Tree {}
        if !saved.offline { return 6 }
        apply(mut saved,"",Options {})
        if saved.dirs[0].bytes!=131072 { return 7 }
        let m=render(t,0,320,180,Options {})
        if Win.png(wide("test.png"),m.pixels,320,180)==0 { return 8 }
        0
    }
}
"@
    blood build --release -o test.exe
    if ($LASTEXITCODE) { throw 'Smoke build failed' }
    $p = Start-Process -FilePath "$work\test.exe" -ArgumentList ('"'+$root+'"') -WindowStyle Hidden -PassThru -Wait
    if ($p.ExitCode) { throw "Smoke check failed at step $($p.ExitCode)" }
    Add-Type -AssemblyName System.Drawing
    $image = [Drawing.Image]::FromFile("$work\test.png")
    try {
        if ($image.RawFormat.Guid -ne [Drawing.Imaging.ImageFormat]::Png.Guid -or $image.Width -ne 320 -or $image.Height -ne 180) {
            throw 'Invalid exported image'
        }
    } finally { $image.Dispose() }
    Write-Output 'NTFS metadata, hard links, byte comparison, cache and PNG passed'
} finally {
    Pop-Location
    $resolved = (Resolve-Path -LiteralPath $work).Path
    if ($resolved -eq $work -and (Split-Path -Leaf $resolved) -match '^tilewood-smoke-[a-f0-9]{32}$') {
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
