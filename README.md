# Tilewood

**See where your disk space went and what changed since the last scan.** Tilewood is a portable disk usage analyzer for Windows and Linux, inspired by SequoiaView.

[Download for Windows or Linux](https://github.com/LoireLab/Tilewood/releases/latest)&emsp;[Quick start](#quick-start)&emsp;[Benchmarks](#benchmarks)&emsp;[Build from source](#build-from-source)&emsp;[Русская инструкция](README.ru.md)

> **English and Russian** are available. Tilewood follows the system language and uses English outside Russian locales. Choose **••• → Language / Язык** to switch without restarting.

![Tilewood on Windows showing a sample Studio folder. Forest.mp4 is the largest file at 245 MiB.](preview.png)

Each tile is a file. Its area shows its size, its color shows its type, and the shading groups files into folders. In this sample, four audio and video files take up 474 MiB, almost half the folder.

## What changed?

The Studio folder grew by **48 MiB** even though `Archive.zip` got **123 MiB smaller**. Compare two scans and you can see why. `Forest.mp4` grew by 95 MiB and a new `Export.zip` added another 76 MiB.

![Comparison of two Studio scans in dark mode. Green shows the smaller archive, red the larger video, blue the new export and gray the unchanged files.](docs/compare.png)

To try this, press **Ctrl+S** to save an XML snapshot outside the folder. Later, press **F5** to rescan, then choose **Compare** and open the earlier snapshot. Use logical sizes and the same filters both times. Tilewood matches full paths, so a rename appears as a removal and an addition.

## Downloads

Extract the [release archive](https://github.com/LoireLab/Tilewood/releases/latest) to a writable folder. No installer or compiler is required.

| Platform | Run | Tested with v1.2.1 |
| --- | --- | --- |
| Windows x64 | `Tilewood.exe` | Windows 10 Pro 22H2, build 19045. The executable is unsigned. |
| Linux x86_64 | `./Tilewood` | Debian 12 in Docker |
| Linux ARM64 | `./Tilewood` | Debian 12 under emulation |

**Windows.** Windows 11 x64 is a target, but hasn't been tested here. Windows 11 on Arm would use [x64 emulation](https://learn.microsoft.com/windows/arm/apps-on-arm-x86-emulation). Server would require Desktop Experience. Individual editions and older Windows 10 builds are unverified. This binary doesn't support 32-bit Windows, Windows 10 on Arm, S mode or Server Core.

**Linux.** Requires a graphical session, GTK 3 and glibc 2.34 or later. The scanner skips symbolic links, special files, non-UTF-8 names and other devices. Scan each volume separately. GTK watches only the selected directory. Press **F5** after changes in subfolders. Moving files to the trash is disabled.

**macOS.** The experimental AppKit port targets Apple Silicon. No verified macOS build is available for v1.2.1.

## Quick start

1. Press **Ctrl+O** (**Open**) and pick a drive or folder. Hover over a tile to see its path. Double-click to go deeper, press **Backspace** to go up or **Home** to return to the root.
2. Press **Ctrl+F** to search by name, or **F3** to filter by pattern, size and date. Try `*.png;*.jpg` with a minimum size of `5M`. Search, filters and rankings reuse the scan in memory.
3. Choose **Rankings** for the largest files, old files, empty folders or a breakdown by extension. Check the skipped count before treating a folder as empty.

| Button | What it does | Shortcut |
| --- | --- | --- |
| Open | Open a folder or enter a path | Ctrl+O / Ctrl+L |
| Map | Return to the treemap | |
| Search | Search names | Ctrl+F |
| Filters | Filter by name, size or date | F3 |
| View | Change layout, shading, colors and sorting | F4 |
| File | Save a snapshot or export data and images | Ctrl+S saves XML |
| Compare | Compare with an earlier snapshot | |
| Size | Switch between logical, allocated and unique allocated space | |
| Duplicates | Check the current selection for identical files | Esc cancels |

### Language

Choose **••• → Language / Язык → English** or **Русский**, then **Apply**. Choose **System** to follow the operating system. The preference is saved on normal exit. Changing languages while viewing a comparison or duplicate groups takes you back to the map. File names and paths stay as they are. System dialogs may follow the OS language.

### Extra disk reads

A normal scan uses logical sizes. **Size** can request allocation metadata and count each hard-linked file once. Unique allocation is an estimate. It excludes filesystem overhead and doesn't account for shared blocks.

**Duplicates** groups nonempty files by size, skips repeated hard links, checks both ends and then compares the remaining candidates byte for byte. This can take much longer than the initial scan. Tilewood never removes duplicates automatically.

### Snapshots and privacy

Open saved scans offline, export file lists to CSV or JSON, or save the map as PNG or BMP. XML and TRE imports support a subset of the original formats in UTF-8 up to 512 MiB. Empty files count toward the live total but have no area and are omitted from snapshots. **Snapshots and exports can include private paths.** Review them before sharing.

On Windows and Linux, settings, favorites and recent paths live in `Tilewood.data/settings.json` beside the executable. Set `TILEWOOD_EPHEMERAL=1` to bypass the local profile. Scan history is opt-in.

On Windows you can also pass a path or a snapshot on the command line. Explorer integration is optional. Run `.\Explorer.ps1 Enable` for the current user or `.\Explorer.ps1 Disable` to remove it.

```powershell
.\Tilewood.exe "D:\Studio"
.\Tilewood.exe -f "D:\Reports\studio.xml"
```

## Benchmarks

A warm-cache NTFS scan on Windows 10 Pro 22H2 with a Ryzen 7 7800X3D counted **1,077,052 files** and skipped 44 entries. Six paired runs alternated version order. Counts and tree digests matched across all twelve runs.

| Median elapsed time | v1.1.0 | v1.2.0 |
| --- | ---: | ---: |
| Scan only | 1.410 s | 1.400 s |
| Scan, filter and render an 814 × 499 map | 1.478 s | 1.469 s |

These timings exclude startup, allocation checks and duplicate detection. Six pairs on one machine are a small sample. Cold disks, other filesystems and different directory structures can give very different results.

To compare your checkout with v1.1.0, fetch the Git tags and run `.\benchmark.ps1 -Path "D:\Studio" -Runs 6` on a stable directory.

## Build from source

Tilewood uses [Blood](https://github.com/anomalyco/blood) for shared logic and native platform code for Win32, GTK 3 and AppKit. Add the `bin` directory from [Blood 0.0.28](https://github.com/anomalyco/blood/releases/tag/v0.0.28) to your PATH. Run these commands from the repository root.

**Windows x64** requires PowerShell 7, Visual Studio C++ tools and the Windows SDK. Windows support in Blood is experimental.

```powershell
$env:BLOOD_CPU = "generic"
.\build.ps1 -Output .\Tilewood.exe
.\smoke.ps1
```

**Linux** requires Clang 16 or newer, LLD, a C compiler, pkg-config, GTK 3 development headers, Python 3, Xvfb and xauth. For the experimental **macOS** build, use Apple Silicon, macOS 15, Xcode Command Line Tools and Python 3.

```sh
bash native/build.sh
```

See the [desktop workflow](https://github.com/LoireLab/Tilewood/actions/workflows/desktop.yml) for the build and test steps on each platform.

## Origins and license

Tilewood is an independent implementation inspired by SequoiaView and the papers [Squarified Treemaps](https://vanwijk.win.tue.nl/stm.pdf) and [Cushion Treemaps](https://vanwijk.win.tue.nl/ctm.pdf). It includes no SequoiaView code or assets.

[MIT License](LICENSE)
