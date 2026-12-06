# WaveCrate

A native Windows sample browser for large WAV collections and ZIP sample packs.
Browse, preview and curate samples without importing the whole collection.

The Windows app uses the [Sample crate icon](Assets/Icons/sample-crate.svg).
The [original four icon designs](Assets/Icons/concepts.svg) are kept for reference.

**Current scope:** navigate local folders and ZIP sample packs, preview WAV files, zoom, pan or seek
within their waveform overviews, and select or loop a region. E1.1 provides gain editing,
undo/redo and export to a new WAV; E1.2 adds peak normalisation and reverse.
E1.3 adds fade in/out with explicit shapes. E1.5 adds crop to selection only.
Sample cleaning adds trim silence, DC offset removal and polarity inversion.
Remove-selection, sample-level zoom, zero-crossing snap, format conversions and
a persistent catalogue remain deferred.

**Current status:** M1, M1.1, M2, M2.1, M2.2, M4, E1.1-E1.3 and the crop portion
of E1.5 are implemented, along with the three sample-cleaning operations.
M3 (file management) was withdrawn.
Release compilation was last verified for M2.2.
Clean-machine compatibility remains a release task.

## Stack

| Component | Choice | Status |
| --- | --- | --- |
| Language | C++20 | Built |
| Desktop UI | JUCE 9.0.5, pinned to a source commit | Folder controls, sample transport and resizable panes |
| Build | CMake presets, Ninja and MSVC | Debug and Release built |
| Catalogue/search | SQLite with FTS5 | Planned (deferred epic E2) |
| ZIP access | Statically linked libzip and zlib | Read-only ZIP folders and session preview cache |
| Audio | JUCE audio formats, devices and a preview transport | Streamed WAV preview implemented |
| Waveform | Background min/max peak generation and a bounded overview cache | Mono/stereo overview, zoom, pan, seeking and region selection implemented |

This is a standalone application. It will not host or build VSTs or other plug-ins.
It does not use .NET, Electron or WebView2.

## Using the browser

Use **Open...** beside the Folders heading (Ctrl+O) to choose a folder, or navigate
using the tree and its location selector. The selector lists the current folder,
its parents (including folders inside a ZIP), then other drives. Choose a parent
in the selector or tree to return to it. Selecting a folder updates the sample list on the right.
The opened folder shows its immediate subfolders automatically; expand a branch
to discover deeper folders on demand, or collapse it to keep the tree compact.
The sample list includes .wav and .WAV files directly inside that folder, sorted
by filename; it does not recursively collect samples from subfolders.

On launch, WaveCrate reopens the same library root and expands the path to the
last folder you selected, including the exact subfolder inside a ZIP. Parents
and neighbouring folders remain available in the tree. Long paths in the folder
selector are shortened on screen rather than squeezed to fit. On first use, or
if the saved location cannot be opened, WaveCrate starts in your Windows home folder. No sample is selected or
played automatically. The location is stored in `%APPDATA%\WaveCrate\settings.xml`;
delete that file while WaveCrate is closed to reset it.

### Browsing a ZIP pack

Open the **folder containing the ZIP**, then expand the pack in the tree. A
zipper icon distinguishes packs from normal folders. Select a folder inside the
pack to see its WAVs. Browsing reads the ZIP directory, not the audio. The Size
column shows the uncompressed file length; audio details appear after selection.

Selecting a WAV prepares only that entry. Enter, double-click or Play during
preparation requests playback when ready; Escape cancels playback, and changing
selection discards the old request. Seeking, waveform regions and looping work
as for local files. Stored and Deflate entries are supported, not password-protected
entries or nested archives. If the archive changes, reopen the containing folder.

The session cache keeps up to 512 MiB or 128 temporary WAVs, at most 256 MiB per
entry. It evicts the least recently used files that no reader needs and removes
its files on normal exit. Packs with more than 65,536 entries are not browsed.
WaveCrate never writes to the ZIP or extracts a whole pack.

### WAV details and preview controls

The file view shows duration, file size, channel count, sample rate and audio
bitrate. WAV details load in the background without decoding the recording.
Columns can be resized; narrow panes scroll horizontally.
Unavailable details are marked with a dash, with the reason in the row tooltip.
Size is the file length, not the allocated disk space. Bitrate describes the
uncompressed audio payload, not container metadata or the playback device rate.

The full-width upper pane displays the selected sample's waveform. Play, Stop and
playback position are in the transport bar directly below it, together with
selection and loop status. File metadata stays in the sample list and is not
repeated under the waveform. The **Sample** menu below the title bar provides editing and export;
there is no separate editing button row. Drag the horizontal and
vertical dividers to resize the panes. Fonts and neutral colours follow a
Windows-style desktop presentation, with the system light/dark setting.
Main text is 16 px, status text and tooltips are 15 px, and folder headings are
18 px (before Windows display scaling). Folder and sample rows have extra spacing.
In narrow windows, playback details move below the transport controls rather than
being squeezed into small text. Long paths and status messages are shortened on
screen, with their full text available in tooltips.

The waveform uses a Cool studio palette: a shaded teal/cyan fill, fine peak
outlines and faint amplitude guides over a subtle background gradient.
The amber playhead has a 3 px line, contrasting outline and triangular head;
violet selection boundaries have larger square handles. Colours adapt to the
Windows light/dark theme. Static waveform artwork is cached at the display's
pixel scale, so playhead updates do not redraw the gradients and peak outlines.
Playback position updates target 60 Hz while playing; idle status updates use
10 Hz. The marker follows the actual transport position, including seeks and
loop wraps. These are display changes only.

Folder discovery and audio file preparation run in the background.

Waveforms initially show the entire recording. Stereo files default to a combined
view, showing the lowest and highest peaks from either channel in one lane. Use
the menu bar's **View > Stereo waveform** to show separate channels, or
**View > Combined waveform** to combine them. A tick marks the current choice.
Mono files always use one lane. The choice lasts for the current session and
changes the display only, not playback. Peaks are generated in the background
using bounded read buffers and at most 4,096 bins per channel. The in-memory
cache retains up to eight summaries and invalidates them when the source size or
modification time changes. It is not a persistent disk cache, and the first
overview of a long recording may take time to generate.
Changing selection clears stale results; empty/loading/error states are explicit.
Use the mouse wheel or the -/+ buttons to zoom. **Zoom selection** frames the
selected region, keeping the selection and playback unchanged. Selections shorter
than one peak bin are shown centred in the smallest available view, clamped at
the sample edges. Hold the right mouse button and drag left/right to pan a zoomed
waveform, or use Shift+wheel or the horizontal scrollbar. Fit restores the full
recording. Zoom uses the existing overview, down to one peak bin; higher-resolution
and individual-sample detail are not loaded yet. Changing samples resets the view.

Click the waveform to seek. Playback continues if already playing; otherwise the
new position is held for the next Play. The cursor tracks playback within the
visible range without automatically moving the viewport. Stop rewinds to zero,
and Play after the end of a file starts again from zero.

Drag across the waveform to select a region; drag near an edge to adjust it. A
click without dragging seeks and clears the selection. With a selection, Play
starts at the selection start (or the cursor, if it is inside the selection) and
stops at the selection end. The Loop toggle (L) loops the selection, or the whole
sample when nothing is selected. It defaults off and stays set when you change
samples. The Loop button and transport position text show the current loop mode;
there is no redundant loop reminder over the waveform.
Selections are frame-accurate and not saved. Selecting and auditioning alone do not
change audio. **Escape** clears the waveform selection, stops playback and
rewinds to the start. It leaves edits, zoom/pan and the Loop toggle unchanged.
The Stop button still rewinds without clearing the selection. Gain and export
are described below.

Select a file to prepare it, then use Play or the keyboard. Selection alone does
not start playback; changing the selection or folder stops the previous sample.

| Action | Control |
| --- | --- |
| Select a sample | Click a row, or Up/Down in the list |
| Play from the current position | Play, Enter or double-click |
| Play/stop | Space, including cancellation of a pending Play |
| Stop and rewind, keeping the selection | Stop |
| Clear selection, stop and rewind | Escape |
| Show combined or separate stereo waveforms | View > Combined waveform / Stereo waveform |
| Open the waveform view menu | View or Alt+V |
| Zoom in/out | +/- buttons, or mouse wheel over the waveform |
| Zoom to the selected region | Zoom selection or Z |
| Pan the waveform | Right-drag, Shift+wheel, horizontal wheel or scrollbar |
| Show the whole waveform | Fit |
| Seek | Click within the waveform |
| Select or adjust a region | Drag in the waveform, or drag a selection edge |
| Loop selection or whole sample | Loop or L |
| Open the editing menu | Sample, Alt+S or F10 |
| Change audio gain | Sample > Gain... |
| Normalise the selected audio or whole sample | Sample > Normalise... |
| Reverse the selected audio or whole sample | Sample > Reverse |
| Fade the selected audio or whole sample | Sample > Fade in... / Fade out... |
| Keep only the selected audio in the working sample | Sample > Crop to selection |
| Trim leading/trailing silence from the whole sample | Sample > Trim silence... |
| Remove the mean bias from each audio channel | Sample > Remove DC offset |
| Flip the sign of selected audio or the whole sample | Sample > Invert polarity |
| Undo an audio edit | Sample > Undo or Ctrl+Z |
| Redo an audio edit | Sample > Redo, Ctrl+Y or Ctrl+Shift+Z |
| Discard the working edits | Sample > Discard edits... |
| Export whole sample or selection to a new WAV | Sample > Export WAV... or Ctrl+E |
| Cancel a background edit or export | Sample > Cancel processing |

The preview uses the default Windows output device in WASAPI shared mode, at a
fixed half-scale gain. No recording input is opened. Device selection and adjustable
volume are later work.

Supported files are mono/stereo little-endian RIFF/RF64 WAVs with 8/16/24/32-bit
integer PCM or 32-bit floating-point samples, at 8,000 to 384,000 Hz. Unsupported,
missing or malformed files produce an error in the preview panel. Unused WAV
metadata is skipped. Audio is streamed through bounded read-ahead rather than
loading entire recordings.

The current folder list is not a persistent catalogue. It does not watch for
external changes; reopen the folder to refresh it. A successful export to the
displayed local folder refreshes the listing automatically in the background,
without changing the selected sample or discarding edits. Exports elsewhere do
not change the current listing. Preview, region selection and
working-session edits never modify source WAVs or ZIP packs.

### Audio editing and WAV export

Choose **Sample > Gain...**, set **Gain dB** in the dialog, then choose **Apply**.
Cancel closes the dialog without changing audio. A selection targets only that range;
with no selection, gain applies to the whole sample. Both stereo channels use the
same gain. The range is -60 to +24 dB; affected peaks above full scale are
hard-clipped, not limited. Audio outside the selection and the sample's duration
are unchanged. This is an audio edit, separate from the fixed playback volume.

**Sample > Normalise...** sets the peak level of the current edited selection, or
the whole sample without a selection. The target defaults to -1 dBFS and can be
set from -60 to 0 dBFS. Both stereo channels use one gain, preserving their
balance. This is peak normalisation, not RMS or loudness normalisation. Silent
audio is left unchanged with a status message; normalising already-target audio
does not add an undo step. Analysis and rendering run in the background.

**Sample > Trim silence...** removes leading/trailing silence from the whole
edited sample, regardless of selection. Set a threshold from -120 to 0 dBFS
(default -60) and padding from 0 to 1000 ms (default 0). Frames exceeding the
threshold in either channel are retained, with padding on both ends. Apply
remembers the settings for this session; Cancel changes nothing. Audio entirely
below the threshold, or already trimmed with the requested padding, stays
unchanged without discarding redo history.

**Sample > Remove DC offset** measures the selected audio, or the whole sample,
and subtracts each channel's own mean. Zero-offset channels are unchanged.
Changed peaks beyond full scale are hard-clipped, as with gain.
Zero DC in every channel is a no-op that retains redo history.

**Sample > Invert polarity** negates sample values in the selection, or the whole
sample. Duration and channels are unchanged. Floating-point headroom is retained.
On integer PCM export, the unrepresentable positive counterpart of the minimum
negative sample is clipped to the largest positive value.

**Sample > Reverse** reverses frame order in the selection, or the whole sample
without a selection. Stereo channels remain paired. Audio outside the selection,
duration, sample rate and channel count are unchanged; a one-frame range is a
no-op. Gain, normalisation, reverse and fades can be combined and undone in order.

**Sample > Fade in...** and **Sample > Fade out...** offer **Linear** and
**Equal-power** shapes, with Apply/Cancel. Linear uses a straight amplitude ramp;
Equal-power uses a sine ramp that retains more level through the fade. Linear
is the default. Apply remembers the shape for both directions during the session;
Cancel does not change audio or the remembered choice.

A fade spans the entire selection, or the whole sample without a selection.
Select a shorter region for a shorter fade; there is no separate duration control.
Both stereo channels use the same gain. Fade in starts at exactly zero and ends
at full gain; fade out starts at full gain and ends at exactly zero. A one-frame
range is unchanged with a status message. Affected audio is hard-clipped at full
scale, as with gain. Audio outside the range, duration,
sample rate and channel count stay unchanged. Exporting only part of a faded
region keeps its existing envelope rather than stretching the fade to fit.

**Sample > Crop to selection** keeps only the selected [startFrame, endFrame)
audio and rebases it to frame zero. It is disabled without a selection.
Both channels are kept together, with no rate or format conversion.
A selection covering the whole sample is unchanged and retains redo history.
Crop is undoable; original WAVs and ZIP packs are never modified.

Playback stops for an edit. Play then auditions the committed edited audio, using
the existing region and loop controls. The waveform refreshes without changing a
compatible zoom range or selection. Crop and duration-changing silence trims
rewind to zero, clear the selection and fit the shortened waveform.
Undo/redo that changes duration also clears
the selection and fits the waveform; the Loop toggle stays unchanged.
Other undo/redo operations preserve compatible selection and navigation.
**Sample > Discard edits...** confirms restoring the original and clearing history.
Undoing all edits also returns to the original.

**Sample > Export WAV...** writes the edited whole sample, or just the current selection, to a
new WAV. It keeps the source sample rate, channels, bit depth and PCM/float
encoding. Export format conversions are not implemented.
Existing destinations are never overwritten, including the
original WAV. ZIP entries export to ordinary files outside the pack. WAV metadata
such as cue markers and embedded tags is not copied.

Edits are session-only. Choosing another sample or folder discards the current
edits and undo/redo history without a prompt, and cancels pending processing.
Export first if you want to keep the edited audio. Originals remain unchanged.
Exporting a selection does not mark the rest of the edited sample as exported.
A whole export keeps undo/redo available until you navigate away. Quitting with
unexported edits or running processing still requires confirmation.

Processing uses cancellable background jobs and temporary working audio. **Sample > Cancel processing**
keeps the last committed audio and history. Source changes and export errors appear
in the status line (hover for the full message). Failed exports can be retried with
a new filename, or edits can be discarded.

History is limited to 32 audio edits. Edited audition uses 32-bit floating-point
working WAVs, at most 512 MiB each; retained readers share a limit of four files and
1 GiB. Export renders from the original and edit history, preserving untouched
integer samples rather than re-quantising the audition file. Output must fit a
standard RIFF WAV; RF64 export is not supported. Limit errors keep existing edits.
The gain dialog now contains only its controls and buttons; the complete slider
track is visible in light and dark themes. The E1.3 incremental Debug app/test
build, 588 waveform/menu/dialog/layout checks and 1,553 edit-session checks passed. These include
rendered positive-track contrast of at least 3:1 against light/dark backgrounds,
fade shapes/endpoints, linked stereo, mixed edit ordering, exact PCM32 and subset
exports, compact-dialog Apply/Cancel and changed-target guards, and
cancellation/history reset when switching samples.
The waveform no longer repeats file-list metadata, and removing the row leaves
no blank strip while retaining playback, selection and loop status.
Native export/confirmation dialogs and audible edited playback were not exercised.

The export-refresh and Escape follow-up passed an incremental Debug app/test
build, 386 sample-browser checks, 140 folder-navigation checks and 598
waveform/menu/selection checks. Actual background exports were checked for
automatic listing updates, metadata and retained source selection/history.
No Release build or audio-device check was run for this follow-up.

The readability follow-up passed an incremental Debug app/test build and
847 waveform/layout/dialog, 394 sample-browser and 141 folder-navigation checks.
Larger controls fit at the minimum window size and across the transport layout
boundary. No Release build or separate native-window visual inspection was run.

The Cool studio follow-up passed an incremental Debug app/test build and
873 waveform/navigation checks, including rendered gradients, contrast and
playhead/selection visibility in light and dark themes. No Release build or
separate native-window visual inspection was run.

The playhead smoothness follow-up passed an incremental Debug app/test build and
1,000 waveform/navigation checks. Cached 1280 x 300 stereo software rendering
averaged 0.482 ms per frame across 60 frames, excluding pixel checks and GPU
synchronisation. Actual client-PC or RDP display smoothness was not observed.

The View-menu and loop-reminder cleanup passed an incremental Debug app/test
build and 928 waveform/menu/rendering checks. Menu choices retain selection and
zoom, and toggling Loop no longer changes the waveform artwork.

Crop to selection passed an incremental Debug app/test build, 1,726 edit-session
checks and 956 waveform/menu/navigation checks. These cover mixed and repeated
crops, exact PCM32 export, shortened audition, undo/redo, cancellation and
selection reset. Audible playback and a separate native-window inspection were
not exercised.

Sample cleaning passed an incremental Debug app/test build, 1,956 edit-session
checks and 996 waveform/menu/dialog checks. These cover per-channel DC analysis,
selection boundaries, linked stereo trim/padding, no-op history, PCM32 polarity,
float headroom, mixed edits, cancellation and trim Apply/Cancel/target guards.
Audible playback and a separate native-window inspection were not exercised.

## Minimum Windows toolchain, without the Visual Studio IDE

Use **Build Tools for Visual Studio**, not the Visual Studio IDE. In the installer,
choose Desktop development with C++ and retain these components:

| Required component | Purpose |
| --- | --- |
| MSVC x64/x86 C++ build tools, VS 2022 or newer | Compiler, linker and C++ standard library |
| One current Windows 10/11 SDK | Windows headers, import libraries, resource compiler and manifest tools |
| C++ CMake tools for Windows | CMake and Ninja |

The project requires CMake 3.24 or newer. Prefer the current CMake supplied with
your build tools. A separate portable CMake and Ninja installation also works.

Do not add the Visual Studio IDE, .NET workloads, MFC, ATL, C++/CLI, UWP or game
development workloads for this project. Git is already available and useful for
source control, but the JUCE source download uses HTTPS and does not need a Git
checkout.

The Windows SDK is a **build-time requirement**, not something shipped to users.
Changing from MSVC to clang-cl would not remove its Windows header/library
requirements. The configured path is MSVC, to keep the first build straightforward.

The application and JUCE modules use the static MSVC runtime: /MT in Release and
/MTd in Debug. The intended release is a native executable with no separate
runtime installer. Windows system DLLs are still required. Confirm the final
release dependencies on a clean machine before distributing it.

### What was installed on the development machine

The user installed **Visual Studio Build Tools 2022**, with the **Desktop
development with C++** workload and its recommended components, on 21 November
2026. This is the command-line Build Tools product, not the Visual Studio IDE.
The installed tools were inspected on 23 November 2026:

| Component | Installed version | How it was supplied |
| --- | --- | --- |
| Visual Studio Build Tools 2022 | 17.14.45 (installation build 17.14.37906.3) | WinGet package Microsoft.VisualStudio.2022.BuildTools |
| MSVC v143 x64/x86 toolset | 14.44.35207 toolset directory; cl reports 19.44.35230 | C++ workload |
| Windows 11 SDK | 10.0.26100.0 headers/libraries directory; rc.exe and mt.exe report 10.0.26100.9457 | C++ workload, serviced SDK |
| CMake | 3.31.6-msvc6 | Bundled C++ CMake tools for Windows |
| Ninja | 1.12.1 | Bundled C++ CMake tools for Windows |
| Git for Windows | 2.56.1.windows.1 when inspected | Already present, not installed for WaveCrate |
| PowerShell | 7.6.10 when inspected | Already present; the helper also supports Windows PowerShell |

Build Tools is installed under:

```text
C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools
```

Compiler tools are under its `VC\Tools\MSVC\14.44.35207\bin\Hostx64\x64` directory.
CMake and Ninja are under its `Common7\IDE\CommonExtensions\Microsoft\CMake`
directory. Windows SDK headers, libraries and tools are under:

```text
C:\Program Files (x86)\Windows Kits\10
```

The key installed workload/component IDs are:

```text
Microsoft.VisualStudio.Workload.VCTools
Microsoft.VisualStudio.Component.VC.Tools.x86.x64
Microsoft.VisualStudio.Component.Windows11SDK.26100
Microsoft.VisualStudio.Component.VC.CMake.Project
```

The workload also selected MSBuild, C++ core build/desktop components, the Windows
Universal CRT, the Visual C++ Redistributable, AddressSanitizer, testing tools,
vcpkg, Roslyn compilers and text-templating support. These are installer-supplied
development components; WaveCrate does not use all of them. In particular, this
build uses Ninja rather than MSBuild and does not use vcpkg or Roslyn. Their
presence does not make the application a .NET app or add installation requirements
for its users.

**JUCE is not installed system-wide.** CMake downloads JUCE 9.0.5, pinned to commit
`d60b7a78030661574a615b586d9325ba7a7fa7dd`, into
`out\build\<preset>\_deps\juce-src` and builds it with the application.
No Projucer, VST SDK, separate JUCE installer, SQLite or libzip installation is
required by the current build. Intelligent Terminal, Copilot, Node.js and Python
are not build prerequisites.

### Reproduce the setup on another Windows x64 machine

Open **PowerShell as administrator** on the new machine and run:

```powershell
winget install --id Microsoft.VisualStudio.2022.BuildTools --exact --source winget `
    --override "--wait --passive --norestart --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"
```

This repeats the workload selection used here, including its recommended
components. It is not the smallest possible installation. If selecting components
manually, use the required-component table above. CMake and Ninja come with the
C++ CMake tools component; there is no need to install them separately.

The command selects the current servicing release of the **2022 Build Tools**
package. It does not pin every tool to the version snapshot above. Those versions
record the working setup, not an exact-version requirement for WaveCrate.

Let installation finish and restart Windows if the installer requests it. On the
original machine the SDK stage alone took about 12 minutes, so an unmoving
progress indicator did not mean installation had stopped.

Copy or clone this repository onto the new machine. Git is only needed if using
Git to obtain/manage the source. Do **not** copy `out` from the old machine:
CMake caches contain machine-specific paths. The first build needs internet access
to download the pinned JUCE source.

Then use a normal, non-administrator PowerShell window:

```powershell
Set-Location D:\personal\wavecrate  # Replace with the new checkout location.
.\scripts\build.ps1
.\scripts\build.ps1 -Configuration Release
```

The build helper loads the installed x64 tools automatically in a child process.
You do not need to launch Visual Studio, edit the system PATH, or use an
administrator shell for builds. Output paths and launch commands are below.

If setup fails:

- **WinGet says already installed, but tools are missing:** a partial Build Tools
  installation can still be registered. Open Visual Studio Installer and resume
  or modify **Build Tools 2022**, ensuring the C++ workload and its recommended
  components are selected. Repeating WinGet install does not necessarily complete
  missing components.
- **Exit code 5007 / passive mode requires elevation:** rerun installation from
  an administrator PowerShell window.
- **build.ps1 reports missing tools:** ensure the C++ compiler, SDK and CMake
  component installation completed. Use the current repository script, which
  includes automatic environment loading and the exit-code discovery fix.

## Build

From an ordinary PowerShell window:

```powershell
Set-Location D:\personal\wavecrate
.\scripts\build.ps1
& .\out\build\windows-debug\WaveCrate_artefacts\Debug\WaveCrate.exe
```

The helper discovers installed C++ Build Tools and loads their x64 developer
environment in a child process when needed. It then checks prerequisites,
configures and builds. It does not install anything, change system settings or
modify the calling terminal's PATH. An existing x64 developer shell also works.

For a release build:

```powershell
.\scripts\build.ps1 -Configuration Release
& .\out\build\windows-release\WaveCrate_artefacts\Release\WaveCrate.exe
```

### Makefile shortcuts

The root Makefile wraps the same build helper. Debug is the default target.
From the **x64 Native Tools Command Prompt**, run:

```bat
nmake debug
nmake release
nmake clean
nmake clean-debug
nmake clean-release
```

Microsoft NMake is included with the MSVC build tools. In an ordinary PowerShell
window, invoke it using `&` followed by the quoted full path to `nmake.exe` and
the target. No GNU Make installation is required. If GNU Make is already on PATH,
use `make debug`, `make release` or the same clean targets.

`clean` removes generated build outputs for both configurations. It keeps the
CMake configuration and downloaded JUCE source, and skips configurations that
have not been built. Close WaveCrate before cleaning its configuration.
The helper also supports cleaning directly:

```powershell
.\scripts\build.ps1 -Clean
.\scripts\build.ps1 -Configuration Release -Clean
```

To run CMake directly, use the **x64 Native Tools Command Prompt** so the compiler
and SDK are in that shell's environment:

```bat
cd /d D:\personal\wavecrate
cmake --preset windows-debug
cmake --build --preset windows-debug
```

The first configure downloads the pinned JUCE source from GitHub into the ignored
build tree. It also compiles JUCE's build helper, so configure itself needs the
compiler. Allow more time for the initial build.

To use an existing matching JUCE source checkout without downloading it:

```powershell
cmake --preset windows-debug "-DFETCHCONTENT_SOURCE_DIR_JUCE=C:\path\to\JUCE"
cmake --build --preset windows-debug
```

Machine-specific overrides belong in CMakeUserPresets.json, which is ignored.

## First-window acceptance

After a successful build:

1. Launch WaveCrate.exe. A window titled WaveCrate should show the empty-state UI
   without opening a console.
2. Resize, minimise, maximise and restore the window. Check that text remains visible.
3. Close the window and check that the process exits.
4. Repeat with the Release build. Before release, inspect DLL dependencies with
   `dumpbin /dependents` and test on a clean Windows machine.

## Tests

From the x64 developer environment:

```powershell
cmake --preset windows-debug
cmake --build --preset windows-debug-tests
ctest --preset windows-debug
```

The suite covers folder filtering/replacement, keyboard callbacks, WAV validation,
latest-request loading, waveform extrema/caching, cancellation, pending-play commands and cleanup. It does not open an audio output
device. The app and test runner share one static library, so JUCE is not compiled
again just to build the tests.

For a focused browser check during UI iteration:

```powershell
& .\out\build\windows-debug\WaveCrateTests.exe --test "Sample folder browser"
& .\out\build\windows-debug\WaveCrateTests.exe --test "Folder navigation"
```

For the waveform data/cache checks only:

```powershell
& .\out\build\windows-debug\WaveCrateTests.exe --test "Waveform data"
```

For waveform navigation only:

```powershell
& .\out\build\windows-debug\WaveCrateTests.exe --test "Waveform navigation"
```

An optional hardware check opens the default output and plays a quiet generated
test tone:

```powershell
& .\out\build\windows-debug\WaveCrateTests.exe --audio-device
```

It checks this process's Windows audio-session meter, transport progress, playing seeks, Stop and
end-of-file behaviour. It does not record microphones or other applications.
An unavailable device or session meter is reported as blocked, not a pass.
This checks the digital output path, not subjective listening quality or physical
speaker output. Device disconnection and slow/unavailable-drive stress checks
remain future robustness work.

## Layout

```text
wavecrate\
  AGENTS.md
  CMakeLists.txt
  CMakePresets.json
  Makefile
  PLAN.md
  README.md
  THIRD_PARTY_NOTICES.md
  Source\
    Main.cpp
    MainComponent.h
    MainComponent.cpp
    DesktopLayout.h
    DesktopLayout.cpp
    WaveformData.h
    WaveformData.cpp
    WaveformView.h
    WaveformView.cpp
    ValidatedWavReader.h
    AudioPreview.h
    AudioPreview.cpp
    PreviewCommands.h
    SampleBrowser.h
    SampleBrowser.cpp
  Tests\
    Main.cpp
    AudioPreviewTests.cpp
    SampleBrowserTests.cpp
    FolderNavigationTests.cpp
    WaveformDataTests.cpp
    WaveformNavigationTests.cpp
    PreviewCommandsTests.cpp
    AudioDeviceSmoke.cpp
  scripts\
    build.ps1
  out\                         generated and ignored
```

PLAN.md tracks intended features, dependencies, acceptance criteria and status.
AGENTS.md contains the project rules for coding agents.

## Agent-assisted development

The repository skill at .github\skills\wavecrate-develop\SKILL.md provides a
reusable development process. Supply the feature, fix or scoped plan to work on;
the skill does not select or hard-code a milestone.

```text
/wavecrate-develop Add local WAV browsing and preview using the scope in PLAN.md.
```

To request fleet-mode orchestration explicitly:

```text
/fleet Use the wavecrate-develop skill to add waveform region selection.
```

The lead uses ordinary agents with task-specific roles, not custom agent profiles.
It allows at most two active workers, prevents nested delegation, assigns each
file one owner and permits only one build runner. Small or sequential tasks stay
with the lead. These are coordination instructions, not filesystem access controls
or a replacement for CLI permissions and limits.

The skill is explicit-use only. If this session has not discovered it, use /skills
to reload the skill. No application work starts merely because the file exists.
No custom profiles or global CLI settings are required by this process.

## Licensing

JUCE has its own licensing requirements; a commercial JUCE licence may be required.
Review THIRD_PARTY_NOTICES.md and choose
the appropriate JUCE licence before distributing the application. WaveCrate's own
distribution licence has not been selected; this scaffold does not make that
decision.
