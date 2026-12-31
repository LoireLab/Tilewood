# Tilewood

**See where your disk space went and what changed since the last scan.** Tilewood is a portable disk usage analyzer for Windows and Linux, inspired by SequoiaView.

[Download for Windows or Linux](https://github.com/LoireLab/Tilewood/releases/latest)&emsp;[Quick start](#quick-start)&emsp;[Benchmarks](#benchmarks)&emsp;[Build from source](#build-from-source)&emsp;[Русская инструкция](README.ru.md)

> **English and Russian** are available. Tilewood follows the system language and uses English outside Russian locales. Choose **Settings → Language / Язык** to switch without restarting.

![Tilewood on Windows showing a sample Studio folder. Forest.mp4 is the largest file at 245 MiB.](preview.png)

Each tile shows a file's size by area and its type by color. In this sample, four audio and video files take up 474 MiB, almost half the folder.

Use **View → Folder names on map** to show or hide labels on large folders at the current level. Click a label to select the folder or double-click to open it and see its subfolders. Toggling labels keeps the tiles in place.

## New in 1.3.8

When a folder contains thousands of files, choose **View → Grouping → By scale** to combine the small tiles. In the Workshop sample below, 1,300 small files in Artwork take up 760 MiB. The 305 MiB poster stays visible beside them.

| No grouping (default) | By scale |
| --- | --- |
| [![Workshop with 3,858 individual files](docs/ungrouped.png)](docs/ungrouped.png) | [![The same scan with small files grouped inside each folder](docs/grouping.png)](docs/grouping.png) |

Try **By folder** to compare branches or **By file type** to see what fills each one. Switching views reuses the current scan. Double-click a group to explore it.

## Compare two scans

The Studio folder grew by **48 MiB** even though `Archive.zip` got **123 MiB smaller**. Compare two scans and you can see why. `Forest.mp4` grew by 95 MiB and a new `Export.zip` added another 76 MiB.

![Comparison of two Studio scans in dark mode. Green shows the smaller archive, red the larger video, blue the new export and gray the unchanged files.](docs/compare.png)

To try this, press **Ctrl+S** to save an XML snapshot outside the folder. Later, press **F5** to rescan, then choose **Compare** and open the earlier snapshot. Use logical sizes and the same filters both times. Tilewood matches full paths, so a rename appears as a removal and an addition.

## Downloads

Extract the [release archive](https://github.com/LoireLab/Tilewood/releases/latest) to a writable folder. The archive contains only the executable. No installer or compiler is required. Open **File → Licenses** to read the bundled notices offline. The portable profile is created separately on normal exit.

| Platform | Run | Last tested locally |
| --- | --- | --- |
| Windows x64 | `Tilewood.exe` | v1.3.8 on Windows 10 Pro 22H2, build 19045. The executable is unsigned. |
| Linux x86_64 | `./Tilewood` | v1.3.8 on Debian 12 in Docker |
| Linux ARM64 | `./Tilewood` | v1.3.8 on Debian 12 under emulation |

**Windows.** [Desktop checks for 1.3.8](https://github.com/LoireLab/Tilewood/actions/runs/52971710782) passed on Windows Server 2022 and 2025 and on Windows 11 Enterprise on Arm with [x64 emulation](https://learn.microsoft.com/windows/arm/apps-on-arm-x86-emulation). These checks cover startup, scanning, treemaps, allocation and duplicates. Windows 11 on x64 hardware and older Windows 10 builds remain unverified. Server requires Desktop Experience. This binary doesn't support 32-bit Windows, Windows 10 on Arm, S mode or Server Core.

**Linux.** Requires a graphical session, GTK 3 and glibc 2.34 or later. The scanner skips symbolic links, special files, non-UTF-8 names and other devices. Scan each volume separately. GTK watches only the selected directory. Press **F5** after changes in subfolders. Moving files to the trash is disabled.

**macOS.** The experimental AppKit port targets Apple Silicon. No verified macOS build is available for v1.3.8.

## Quick start

1. Click a drive on the start screen or use the arrow beside **Open** for drives and recent folders. Press **F5** to refresh the drive list. To scan a folder, drop it into the window or press **Ctrl+O**. Hover over a tile to see its path. Double-click to go deeper, press **Backspace** to go up or **Home** to return to the root.
2. Press **Ctrl+F** to search by name, or **F3** to filter by pattern, size and date. Try `*.png;*.jpg` with a minimum size of `5M`. Search, filters and rankings reuse the scan in memory.
3. Choose **Rankings** for the largest files, old files, empty folders or a breakdown by extension. Check the skipped count before treating a folder as empty.

Click to select a file. **Ctrl+C** copies the selected path or the current folder if nothing is selected. The tab counter opens a list of full paths. **Ctrl+Tab** cycles through them.

Click any visible folder in the path to navigate there. Choosing a parent outside the current scan starts a new scan. The copy button always copies the open folder’s path.

The panel counts matching files and folders containing data across the current subtree. Click **Name** or **Size** to sort each level of the list independently of the map. Click again to reverse the order. Files with zero measured bytes appear in Contents and take no map area. When free space is shown, the legend includes its share of the map.

| Button | What it does | Shortcut |
| --- | --- | --- |
| Open | Open a folder or enter a path | Ctrl+O / Ctrl+L |
| Map | Return to the treemap | |
| Full screen | Fill the screen and hide the side panel | F11 / Esc |
| Contents panel | Show or hide the folder list | |
| Search | Search names | Ctrl+F |
| Filters | Filter by name, size or date | F3 |
| View | Change layout, shading, colors and sorting | F4 |
| File | Save a snapshot or export data and images | Ctrl+S saves XML |
| Compare | Compare with an earlier snapshot | |
| Size | Switch between logical, allocated and unique allocated space | |
| Duplicates | Check the current selection for identical files | Esc cancels |

### Map appearance

**View → Grouping** is optional. Wide windows also show the control beside **Filters**. **No grouping** is the default, including for existing profiles. **By scale** combines small items in each folder as the map resizes. Colored bars show the file mix in large groups. **By folder** gives an overview of large branches. **By file type** groups files inside the top-level folders using the legend categories. The choice is saved with your settings. Switching groups uses the current scan and keeps the size metric and filters.

Double-click a summary to open its folder, or to ungroup if you're already there. Double-click a type to see matching files in its folder with grouping off. Clear the type filter from **Filters**. Groups are for navigation only. Snapshot comparison uses its own map.

Use the style menu above the map to choose **Smooth** for solid colors or **Shaded** for the classic cushion effect. **View → High contrast in smooth mode** adds thin folder outlines, alternating shades in the soft palette and light labels for large, dense subfolders. Double-click a label to open that folder. Turn off **View → Soft default colors** for the original palette. Custom color schemes take precedence. Switching keeps the current layout and selection. **View → View and scanning** (F4) offers squares or strips. New profiles start with smooth squares. Existing profiles keep their saved layout. Hover over a tile to see the name, size, share of the map and parent folder.

### Windows memory files

Hover over a tile or its row in the side panel after scanning a drive. Tilewood reads local Windows counters and directory metadata in the background. The card distinguishes disk allocation from usage. If allocation is unavailable, the card labels the size recorded during the scan. Saved snapshots never query live counters.

- **pagefile.sys** shows current and peak paging file usage, plus peak system commit since boot. Unused space in a paging file is reserve capacity. Leave sizing to Windows and review temporary files under **Settings → System → Storage**.
- **hiberfil.sys** shows the hibernation file type when available. The [reduced mode](https://learn.microsoft.com/en-us/windows/win32/power/system-power-states) keeps Fast Startup but disables hibernation and hybrid sleep. Keep full mode if you rely on either feature.
- **swapfile.sys** shows disk allocation. The card has no live fill counter for this file or for the saved hibernation image.

Tilewood disables **Move to Recycle Bin** for these system files. It never executes the suggested command or changes memory or power settings.

### While Tilewood reads

The moving bar and file counter show that the initial scan is running. Larger scans show a partial map. Click a folder in the map or list to read its branch first. **Esc** pauses the scan and **Resume** continues from completed folders. Only the most recent pause is kept. After changes on disk use **F5** for the current branch or **Ctrl+F5** for the whole scan. Moving a file to the Recycle Bin also refreshes its parent folder.

**≥** marks a partial total. Click **Skipped** for a breakdown and up to 1,024 paths. The scanner retains up to 512 example paths per directory and reports any missing details separately. Reopen the target of a link or mount separately to avoid counting it twice. Press **F5** to retry the current folder after access changes.

On Windows, Tilewood counts the logical size of files tagged WIM from directory records. It never follows directory reparse points during traversal. WIM files are excluded from duplicate checks and removal. Disk allocation is counted only when available from directory metadata.

Allocation and duplicate checks show a percentage based on folders and candidate files respectively. Large individual files may take longer than the percentage suggests. **Esc** cancels these checks.

By default a pause lasts until you close the app. With **Save paused scan for 24 h** enabled, normal exit writes paths and metadata to `Tilewood.data/paused.tw` (512 MiB limit). Restart within 24 hours and select **Resume** to finish a local scan as a read-only map. Completed folders may have changed. Open the root again for fresh results. Tilewood removes the saved pause on normal exit after completion, expiry or discard.

### Language

Choose **Settings → Language / Язык → English** or **Русский**, then **Apply**. Choose **System** to follow the operating system. The preference is saved on normal exit. Changing languages while viewing a comparison or duplicate groups takes you back to the map. File names and paths stay as they are. System dialogs may follow the OS language.

### Extra disk reads

A normal scan uses logical sizes. On Windows the scanner uses smaller groups of requests for rotating, USB and network drives when detected. Allocation checks read directory records in batches and fall back to individual file handles when necessary. **Size** can request allocation metadata and count each hard-linked file once. Unique allocation is an estimate. It excludes filesystem overhead and doesn't account for shared blocks.

**Duplicates** groups nonempty files by size, skips repeated hard links, checks both ends and then compares the remaining candidates byte for byte. This can take much longer than the initial scan. Tilewood never removes duplicates automatically.

### Snapshots and privacy

Open saved scans offline, export file lists to CSV or JSON, or save the map as PNG or BMP. XML and TRE imports support a subset of the original formats in UTF-8 up to 512 MiB. Empty files count toward the live total but have no area and are omitted from snapshots. **Snapshots and exports can include private paths.** Review them before sharing.

On Windows and Linux, settings, favorites and recent paths live in `Tilewood.data/settings.json` beside the executable. Set `TILEWOOD_EPHEMERAL=1` to bypass the local profile. Scan history is opt-in.

On Windows you can also pass a path or a snapshot on the command line. For optional Explorer integration, save [Explorer.ps1](Explorer.ps1) beside `Tilewood.exe`. Run `.\Explorer.ps1 Enable` for the current user or `.\Explorer.ps1 Disable` to remove it.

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
.\build.ps1 -Output .\Tilewood.exe -Archive .\Tilewood-portable.zip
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
