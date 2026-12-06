# WaveCrate development plan

Updated: 2026-12-06.

## Goal

Build a fast, native Windows browser for large on-disk WAV collections and ZIP
sample packs. Make listening, finding and curating sounds quick without forcing
users to import or extract whole libraries.

## Status definitions

- **Planned:** agreed direction, not implemented.
- **In progress:** implementation is underway.
- **Blocked:** a named prerequisite prevents completion.
- **Done:** implemented and verified against the acceptance criteria.

## Milestones

| ID | Milestone | Status | Depends on | Acceptance |
| --- | --- | --- | --- | --- |
| M0 | Native application window | Done | None | Debug and Release build; resizable window opens and closes cleanly; no separate runtime installer |
| M1 | Browse and preview local WAVs | Done | M0 | Browse one folder; select and play/stop WAVs; keyboard navigation; malformed files fail safely |
| M1.1 | Navigate subfolders to find samples | Done | M1 | Show subfolders of the opened path; navigate the folder tree; list and preview WAVs in the selected folder |
| M2 | Waveform display | Done | M1 | Render the selected WAV in the existing pane using cached peaks, background generation and bounded memory |
| M2.1 | Waveform navigation | Done | M2 | Zoom, pan and click-to-seek within the selected sample |
| M2.2 | Region selection and audition | Done | M2.1 | Select and adjust a frame-accurate region; play/loop the selection; provide an explicit whole-sample loop toggle |
| M3 | File management | Withdrawn | M1.1 | Removed after implementation; not scheduled |
| M4 | ZIP libraries and preview cache | Done | M2 | Browse ZIP entries as folders without whole-pack extraction; preview via per-entry temporary files; bounded cache and safe invalidation |
| M5 | Scale, recovery and distribution | Planned | M4 | Representative large-folder checks, device/drive-loss recovery and a clean-machine release check |
| E1 | Sample editing | In progress | M2.2 | E1.1-E1.3, E1.5 crop and sample cleaning delivered; conversion and remaining precision tools are separate steps |
| E2 | Catalogue and curation (deferred epic) | Planned | M1.1 | Persistent catalogue, indexing and search; tags, favourites, ratings, notes, collections and saved regions; implement later |

Dependencies describe technical
requirements, not a promise to implement everything in one pass.
M2.1 adds the viewport navigation used by M2.2.
E1.1-E1.3 and crop to selection from E1.5 are implemented. E1.4, the remaining
E1.5 tools and all of E2 remain deferred.
The sample-cleaning follow-up adds trim silence, DC removal and polarity inversion.
Neither epic is a prerequisite for M4 or M5.
Until E2 is scheduled, browsing is folder-based: the folder tree and per-folder
sample lists are the only way to find samples.

## Desktop readability follow-up

Done: main text is 16 px, secondary text/tooltips are 15 px and headings are
18 px; rows, column widths and controls are enlarged to match. The
Windows theme and existing navigation/audio behaviour are unchanged. Narrow windows place
playback details below the controls instead of shrinking the text.
The incremental Debug app/test build and focused waveform/layout/dialog (847),
sample-browser (394) and folder-navigation (141) checks passed. These cover
larger editable gain values, header widths, control fit and non-overlap at the
minimum window size and the single/two-row transport boundary. No Release build
or separate native-window visual inspection was run.

## Cool studio waveform follow-up

Done: theme-aware background and teal/cyan waveform gradients, fine peak
edges and faint amplitude guides. The amber playhead has a 3 px line, contrasting
outline and triangular head; violet selections have larger square handles.
The existing cached peak geometry, frame mapping, playback and navigation are
preserved; outline edges are cached with the peaks.
The incremental Debug app/test build and 873 focused waveform/navigation checks
passed. Rendered light/dark checks cover gradients, waveform/background contrast
of at least 3:1, playhead width and outline contrast, distinct selection handles,
loop-badge overlap and offscreen cursor hiding. No Release build or separate
native-window visual inspection was run.

## Playhead smoothness follow-up

Done: playback display updates target 60 Hz while playing, with idle updates at
10 Hz. The static waveform artwork is cached in a CPU-backed image at the display
pixel scale; position updates redraw only the overlays over that image.
Geometry, source, theme, border and scale changes invalidate the artwork.
The incremental Debug app/test build and 1,000 waveform/navigation checks passed,
including successive marker positions and cache invalidation. Steady-state
1280 x 300 stereo software rendering measured 0.482 ms per frame across 60
frames, below the 16.7 ms budget. This excludes pixel checks and GPU
synchronisation; actual client-PC or RDP display smoothness has not been observed.

## Waveform menu and loop-status cleanup

Done: combined/stereo display choices are in the menu bar's new View
menu, with a tick marking the current choice and Alt+V access. The
transport dropdown and redundant waveform loop badge are removed. The session's view
preference, mono behaviour, selection, zoom, playback and Loop control are unchanged.
Loop mode remains visible in the transport status.
The incremental Debug app/test build and 928 focused waveform/menu/rendering
checks passed, covering menu ticks and routing, preserved navigation and view
preference, transport fit and identical waveform rendering when looping is
toggled. No Release build or separate native-window visual inspection was run.

## M0: first window

| Item | Status |
| --- | --- |
| C++20 GUI application, no plug-in targets | Done: Debug and Release builds passed |
| Pinned JUCE dependency, CMake debug/release presets, Makefile shortcuts and static runtime setting | Done: both presets built; Release imports only Windows system DLLs |
| Native title bar, resize support and simple empty-state UI | Done: window observed and exercised |
| README, agent guidance and this feature plan | Done |
| Available compiler, Windows SDK, CMake and Ninja | Done: user installation completed; x64 tools verified |
| Build, launch, resize and clean shutdown | Done: Debug and Release passed |

Do not mark M0 done until an actual executable has built and its window has been
observed. The agent has not installed or modified system tools.

The user completed the Build Tools installation. MSVC, the Windows SDK, CMake
and Ninja are available in the x64 developer environment. Both builds passed,
and each window was checked for visibility, responsiveness, resizing,
minimise/maximise/restore and clean exit. The welcome screen was inspected.
The M0 Release executable was 4,642,816 bytes and used the Windows GUI subsystem.
Its import table contained only Windows system DLLs, with no external MSVC
runtime imports. Clean-machine compatibility and distribution checks remain
part of M5, not a claim made by this local smoke check.

## M1: local WAV browsing and preview

Scope is one non-recursive local folder, explicit playback and safe file errors.
There is no automatic preview on selection, persistent catalogue, waveform,
region editing, ZIP support or file management.

| Item | Status |
| --- | --- |
| Native folder chooser, virtualised rows and background enumeration | Done |
| Case-insensitive WAV filtering, filename ordering and stale-scan rejection | Done |
| Streamed mono/stereo PCM/float WAV preview through shared WASAPI | Done |
| Play/Stop, Up/Down selection, Enter/double-click and Space/Escape | Done |
| Pending-play cancellation, selection replacement and clean shutdown | Done |
| Malformed/truncated/unsupported WAV rejection with visible errors | Done |
| File-list metadata columns: duration, size, channels, sample rate and bitrate | Done: background metadata and resizable columns; duplicated waveform details removed |
| Debug build, hardware-independent tests and native UI checks | Done |
| Windows audio-session output, transport position, Stop and EOF smoke check | Done |
| Release build and runtime dependency check | Done: only Windows system DLL imports |

The native UI check exercised the actual folder chooser, sample selection,
playback shortcuts, recovery after a malformed file and two-Space cancellation.
The audio smoke check observed a non-zero meter value for this process's output
session. It does not claim subjective listening or physical speaker verification.
Device-loss, blocked-drive shutdown and large-folder stress remain M5 work.

## M1.1: subfolder navigation

Implemented in the Debug build. The opened root is opened and selected after
JUCE rebuilds the tree, so its immediate subfolders are visible. Deeper branches
remain lazy and collapsible. Actual tree selection drives the sample list;
folder selection and root replacement clear stale selection. The incremental build and focused
in-process navigation checks passed, without a Release build or full UI suite.

Opening a path should make it a clear starting point for exploring its subfolders
and finding samples. This is folder navigation, not recursive catalogue indexing.

Acceptance criteria:

- Show the opened folder and its immediate subfolders in the left-hand browser.
- Expand and collapse folders to explore deeper levels, loading children on demand.
- Selecting a folder updates the right-hand sample list with WAVs directly inside
  that folder, retaining the existing preview controls.
- Make the selected folder/path clear and support returning to parent folders.
- Clear stale sample selection and stop the previous preview when changing folders.
- Keep navigation responsive and show useful states for empty or unreadable folders.

Do not scan the entire directory tree, combine samples from every descendant or
add catalogue, waveform, editing or ZIP features. Use targeted navigation checks
and the fast-feedback validation policy in AGENTS.md.

## M2: waveform display

Implemented in Debug: the selected WAV renders as a full-recording mono/stereo
overview. One background worker produces at most 4,096 min/max bins per channel
using a 4,096-frame read buffer. An eight-entry in-memory LRU cache reuses summaries
until file size or modification time changes. This is not a persistent disk cache.
Selection changes discard stale results, and the view handles empty/loading/error
states without blocking playback. It shares the existing validated WAV reader.

Stereo files default to a combined view using the extrema of both cached channels.
The waveform view menu also offers separate stereo lanes. The choice persists
across samples for the session, leaves mono waveforms unchanged and does not alter
playback.

The incremental Debug build, focused waveform checks and shared-reader regressions
passed. A rendered stereo fixture was inspected. No Release build, hardware retest
or full UI suite was run.

This milestone is display only. Do not add zoom, seeking, region selection,
editing controls, export or catalogue functionality in this step.

## M2.1: waveform navigation

Implemented in Debug: -/+ and pointer-anchored wheel zoom, Shift/horizontal-wheel
panning, a horizontal scrollbar and Fit. The view uses a clamped 64-bit source-frame
range; new samples reset to fit, while resizing preserves the range. Zoom is
limited to the cached overview's peak-bin resolution, not new sample-level reads.

Left-click seeking is prepared on the existing audio worker. Playing seeks resume
at the new position; stopped seeks remain stopped and set the next Play position.
Stop rewinds, end-of-file Play restarts, and stale seek requests are discarded.
A cursor shows playback inside the visible range without automatic scrolling.
Region selection, looping and export remain out of scope.

The incremental Debug build and focused viewport/transport checks passed. The
existing short audio-device smoke check confirmed continued output after a playing
seek. Release compilation was subsequently verified at the user's request.
No full UI suite was run.

Implemented navigation quality-of-life additions: **Zoom selection** (button or Z) frames the current
region without changing selection or playback. It keeps the overview-resolution
limit, centring shorter regions in the smallest view and clamping at sample
edges. Right-button dragging pans a zoomed waveform horizontally, with the
waveform following the pointer. It preserves selection and playback, clamps at
the sample edges and updates the existing scrollbar.
The incremental Debug app/test build and focused waveform navigation checks
passed, including short and edge selections, 64-bit ranges, pan direction and
clamping, and unchanged selection/seek callbacks.

## M2.2: region selection and audition

Implemented in Debug. Dragging in the waveform creates a [startFrame, endFrame)
selection of 64-bit source frames; dragging within 5 px of an edge adjusts it.
A click without dragging seeks on release and clears the selection. The selection
is drawn with edge handles and is cleared when the sample changes.

With a region, Play starts at the region start (or the cursor, if inside it) and
stops at the region end; the next Play restarts at the region start. Changing the
region while playing restarts at its start. A Loop toggle (button or L) loops the
region, or the whole sample without one. It defaults off, persists across samples
in the session and toggles without restarting playback. Loops wrap gaplessly; the
loop start is held in a small in-memory buffer so wrapping does not depend on
read-ahead. The Loop button and transport position text show the loop mode.

The incremental Debug build, the hardware-independent test suite with new
region/loop transport and selection cases, and an app launch/close smoke check
passed. Looped playback through an audio device has not been listened to or
measured. Release compilation was subsequently verified at the user's request.
No full UI suite was run.

The original scope follows. Add a selection overlay with adjustable start/end boundaries, stored as 64-bit
audio-frame positions with an exclusive end. Support playing and looping only
that selection. Also provide an explicit whole-sample loop toggle in the playback
controls, available without a region selection. It defaults off to preserve the
existing stop-at-end behaviour. Whole-sample and selection looping must be clearly
distinguished, with visible loop state.

This milestone changes playback and selection only, not audio content.
Named/persistent regions belong to E2; manipulation and export belong to E1.

Each step is a separate, usable increment. Apply the fast-feedback policy in
AGENTS.md rather than running the whole chain or a full UI validation suite.

## M3: file management (withdrawn)

Copy, move and rename with an operation history was implemented and then removed
because the controls did not fit the browser. WaveCrate does not copy, move or
rename existing files; E1.1 exports edited audio to new files.
Revisit file organisation only when explicitly requested, with a new design.

## M4: ZIP libraries and preview cache

ZIP packs appear alongside real folders. Directory reads and selected-entry
extraction run off the UI and audio threads. The read-only libzip source
resolves an entry by archive revision and entry index, not a display name.
Playback and waveform generation share one generated cache file, with leases
to protect active readers. Selection is silent; pending playback follows the
same Play, Stop and selection-change rules as local WAVs.

The initial session budget is 512 MiB, 128 files and 256 MiB per entry. There
is no whole-pack extraction, persistent cache, direct-open command or catalogue.
The Debug build, hardware-independent checks and application launch/close passed.
M4 has not been checked on a clean machine or through a physical audio device.

The browser remembers the opened library root and last selected directory or ZIP
subfolder in per-user settings. Startup expands the branch to that location
without selecting audio. The location selector follows the selected folder,
showing its ancestors before the other drives. Missing or
unreadable locations, including a removed ZIP subfolder, fall back directly to
Windows home. This is navigation state, not a catalogue or persistent audio cache.

## E1: sample editing

Split the epic into **audio edits** and **export conversions**. Audio edits target
the selected [startFrame, endFrame) range, or the whole sample with no selection.
The initial edits preserve duration, sample rate and channel count, and leave audio
outside the selection unchanged. Export conversions apply to the entire output,
whether exporting the whole sample or just a selection.

| Step | Scope | Status | Depends on |
| --- | --- | --- | --- |
| E1.1 | Working edit session, gain, audition, undo/redo, discard and safe new-WAV export | Done | M2.2, M4 for ZIP sources |
| E1.2 | Peak normalisation to a chosen dBFS target and reverse | Done | E1.1 |
| E1.3 | Fade in and fade out, with explicit fade shapes | Done | E1.1 |
| E1.4 | Export sample-rate, channel and bit-depth conversions | Planned | E1.1 |
| E1.5 | Crop to selection; remove, sample-level zoom and zero-crossing snap deferred | Done: crop only; other tools deferred | E1.1 |

Gain is included in E1.1 at the user's request so the edit-session foundation is
usable end to end, rather than exposing undo/redo without any audio operation.
E1.2 adds only peak normalisation and reverse; no later E1 step or catalogue
groundwork is included.

Editing commands live in a **Sample** menu in the application menu bar, not a
permanent row of buttons. Gain opens a compact dialog with a gain control and
Apply/Cancel buttons, without help text. The complete track, including the unfilled
positive side, contrasts with light and dark backgrounds. Apply confirms the edit
and Cancel changes nothing. Undo, Redo, Discard edits, Export WAV and Cancel processing remain
available according to session state. Existing shortcuts are retained; Alt+S or
F10 opens the menu. The menu refactor's incremental Debug app/test build and 540
focused menu/dialog/waveform/layout checks passed, including gain Apply/Cancel,
changed-target rejection and command enablement. The Debug window opened and
closed cleanly. Export/confirmation dialogs and audible playback were not retested.

### E1.1 acceptance

- Apply gain from -60 to +24 dB to the selection, or the whole sample with no
  selection. Apply the same gain to both stereo channels. Hard-clip affected
  samples at full scale; changing gain must not alter audio outside the range.
- Audition committed edited audio using the existing transport and loops. Refresh
  waveform peaks while preserving compatible viewport and selection positions.
- Undo/redo audio edits, drop the redo branch on a new edit, and explicitly
  discard the working session to restore the original.
- Process and export in bounded, cancellable background jobs. Retain active source
  and working-file leases; never process a whole recording on the UI/audio thread
  or load it all into memory.
- Export the current whole sample or selection to a new WAV, keeping source rate,
  channels, bit depth and integer PCM/32-bit float encoding. Do not overwrite any
  destination, original WAV or ZIP. Publish the finished output only on success.
- Expose malformed input, changed sources, limits, write failures and collisions
  as visible errors; failed/cancelled edits must preserve committed history.
- Keep sample and folder navigation available after edits and during processing.
  Navigating away discards the working edits and history without prompting, and
  cancels pending jobs. Preserve originals; export first to retain edited audio.
  Confirm quitting with unexported edits or running processing.

The gain/navigation follow-up Debug build, 549 focused UI checks and 557
edit-session checks passed. Rendered positive-track contrast is at least 3:1
against light/dark backgrounds; the gain dialog has no help text; browsing remains
enabled during edits and processing; changing samples resets history and cancels
the previous render. A pending export chooser cannot export a newly selected
sample accidentally. Native export/confirmation dialogs and audible playback
were not exercised.

The edit-session bounds are 32 audio edits, 4,096-frame read/write blocks,
512 MiB per float32 working WAV, and at most four leased working files totalling
1 GiB. Export uses original audio and operation history, preserving untouched
integer values including PCM32 low bits. Output is standard RIFF, not RF64.
WAV metadata chunks are not copied.

Initial E1.1 verification: the incremental Debug app/test build passed.
Focused edit-session checks (556),
waveform/navigation/layout checks (973) and shared WAV-preview regressions (361)
passed. These cover edited audio values, PCM/float formats and PCM32 low bits,
selection boundaries, history, collisions, changed/deleted originals, cancellation,
leases, control routing and preserved waveform space. The Debug window opened,
responded and closed cleanly. Native export/confirmation dialogs and audible
edited playback were not exercised. No Release build or full suite was run.

Existing overview zoom/pan remains unchanged. E1.5 crop is implemented; its
editing-focused zoom and zero-crossing tools remain deferred.
E1.4 must define mono mixing/channel extraction, dithering, resampling quality,
anti-alias filtering, the lowest supported rate and frame-position mapping.
E1.3 fade policies are defined below.
Catalogue curation belongs to E2.

### E1.2: peak normalisation and reverse

- Add **Normalise...** and **Reverse** to the existing Sample menu, without a new
  toolbar or permanent control row. The normalisation dialog remains compact:
  target dBFS and Apply/Cancel, with no help-text block.
- Peak normalisation measures the current edited target audio and applies one
  scalar gain across both stereo channels. Default target is -1 dBFS; supported
  targets are -60 to 0 dBFS. Larger peaks outside a selection do not affect its
  target level. Silent or already-target audio is an explicit no-op that does
  not discard redo history. This is not RMS or loudness normalisation.
- Reverse reverses frame order inside the selected [startFrame, endFrame) range,
  or the whole recording with no selection. Keep channels paired and audio
  outside the range unchanged. A one-frame range is a no-op.
- Preserve duration, rate, channels, selection and compatible waveform viewport.
  Both operations share the current 32-edit history, audition and safe export.
  Export must preserve exact integer values when a reverse only reorders PCM,
  including PCM32 low bits. Mixed reverse/gain/normalise edits must respect order.
- Use bounded, cancellable background reads for analysis and rendering. Failed or
  cancelled jobs retain committed history/audio; navigation drops working edits
  as in E1.1. Preserve source and cache leases, source-revision checks, format
  preservation, cache limits and atomic no-overwrite output.

The incremental Debug app/test build passed. Edit-session checks (946) and
waveform/menu/dialog/layout checks (518) passed. Cases cover whole/selected
operations across read-block boundaries, linked stereo peaks, measured targets,
quiet/subnormal audio, no-op/redo preservation, mixed edit ordering and clipping,
exact reversed PCM32 export, history/export state, errors and cancellation.
The compact target dialog's Apply/Cancel behaviour and separate remembered
gain/normalisation levels were checked in process. Native export/confirmation
dialogs and audible edited playback were not exercised. No Release build or full
suite was run.

### E1.3: fade in and fade out

- Add **Fade in...** and **Fade out...** to the existing Sample menu. Use a
  compact Shape selector with Apply/Cancel, not a new toolbar or help-text block.
  Default to Linear; remember the last applied shape for both directions during
  the session. Cancel changes neither audio nor the remembered shape.
- Span the selected [startFrame, endFrame) range, or the whole sample without a
  selection. There is no separate fade-duration control. Apply the same
  frame-by-frame gain to both stereo channels, keeping duration, rate, channels
  and audio outside the range unchanged.
- Offer Linear amplitude and Equal-power sine shapes. For N frames, use
  `t = (frame - startFrame) / (N - 1)`. Linear fade in/out uses `t` / `1 - t`;
  Equal-power uses `sin(pi * t / 2)` / `sin(pi * (1 - t) / 2)`. Set the endpoint
  gains to exactly 0 and 1. A one-frame range is an explicit no-op that retains
  redo history. Affected audio is hard-clipped at full scale, as with gain.
- Share the bounded, cancellable edit jobs, 32-operation history, audition,
  waveform refresh and safe format-preserving export. Fades must respect edit
  order when mixed with gain, normalisation and overlapping reverses. Exporting
  part of a faded range must retain the original fade coordinates, not stretch
  the fade over the exported range. Preserve untouched PCM values and unaltered
  full-gain endpoint values, including PCM32 low bits.
- Failed/cancelled edits retain committed audio/history. Reject changed dialog
  targets with a visible status message. Navigation still discards edits and
  cancels processing; originals and ZIPs remain read-only.

The incremental Debug app/test build, 1,553 edit-session checks and 588
waveform/menu/dialog/layout checks passed. Cases cover whole/selected mono/stereo
shapes across read blocks, exact endpoints, one-frame no-op/redo and history
limits, mixed edit ordering, exact PCM32 untouched/unity values and subset
export coordinates, invalid input, changed sources, cancellation and stale
completion. The compact dialogs were exercised in process, including Apply,
Cancel, shape memory, command enablement and changed-target rejection. Native
export/confirmation dialogs and audible edited playback were not retested.
No Release build or full suite was run for E1.3. Crop was added separately below;
conversion, sample-level zoom, zero-crossing and catalogue work remain deferred.

### E1.5: crop to selection only

Done. **Sample > Crop to selection** requires a non-empty selection,
keeps [startFrame, endFrame) and discards audio outside it from the working
sample. Retained audio starts at frame zero and keeps its rate, channels and
encoding. A whole-sample selection is a no-op that retains redo history.

It uses the existing bounded background rendering, 32-operation history, audition
leases and safe new-WAV export. Crops compose with earlier and later edits,
including repeated crops, while preserving exact unscaled integer audio.
Undo/redo restores the corresponding duration; failed/cancelled work preserves
the committed audio, duration and history.

Playback stops and rewinds before editing. On a successful duration change,
clear the selection and fit the waveform. Apply the same reset when undo/redo
changes duration, keeping the Loop toggle unchanged.
Remove-selection, sample-level zoom, zero-crossing snap, format conversions and
catalogue work remain deferred. Do not implement them with crop.
The incremental Debug app/test build, 1,726 edit-session checks and 956
waveform/menu/navigation checks passed. These cover cross-block stereo crops,
single-frame PCM export, mixed and repeated edits, exact PCM32 values,
original-byte preservation, shortened preview/waveform lengths, undo/redo and
export revisions, invalid ranges, history limits, cancellation/stale completion,
menu gating and duration-change navigation reset. No Release build, audio-device
check or separate native-window inspection was run.

### Sample-cleaning follow-up

Done: **Trim silence...**, **Remove DC offset** and **Invert polarity** in
the Sample menu, using the existing background jobs, history and safe export.
Trim silence always targets the whole current edited sample, ignoring selection.
Its Apply/Cancel dialog offers -120 to 0 dBFS (default -60) and 0 to 1000 ms
padding (default 0). A frame is retained if either channel exceeds the threshold.
Keep padding at both ends; audio entirely below threshold is an explicit no-op.
Duration changes use the crop navigation reset.

DC removal measures the current selection (or whole sample) independently for
each channel and subtracts that channel's mean, clipping changed audio at full
scale. Zero-offset channels stay unchanged. Polarity inversion negates sample
values in the selection or whole sample, preserving float headroom; PCM export
clips the unrepresentable positive counterpart of the minimum negative integer.
Zero DC and no-op trims retain redo history. All three operations must compose
with gain, fades, reverse and crop, preserving source validation and leases.
The incremental Debug app/test build, 1,956 edit-session checks and 996
waveform/menu/dialog checks passed. Cases cover independent channel means,
selected and whole edits, linked stereo trim boundaries/padding, already-trimmed
and all-below-threshold no-ops, PCM32 low bits and minimum-value polarity export,
floating-point headroom, mixed crop/reverse/DC/polarity ordering, history limits,
cancellation/stale completion, trim Apply/Cancel and changed-audition guards.
No Release build, audio-device check or separate native-window inspection was run.

### Editing/browser follow-up: export refresh and Escape

Done in Debug. A successful export to the displayed local folder starts a
background list refresh. Existing rows remain usable while scanning; the selected
file is retained by path when rows reorder, without reloading it or discarding
working edits/history. Metadata loads normally for the new export. Exports to
other folders and failed exports do not refresh the current list. Navigating
away cancels the pending refresh. This is not filesystem watching or catalogue
indexing.

Escape clears the waveform region, stops playback and rewinds, including when
the sample list has focus. It preserves edits, zoom/pan and the Loop toggle.
The Stop button keeps the region; right-drag panning remains unchanged.

The incremental Debug app/test build, 386 sample-browser checks, 140
folder-navigation checks and 598 waveform/menu/selection checks passed. Actual
background export completion was checked through the layout and browser,
including reordered rows, metadata, retained edit history, failures and
exports elsewhere. Refresh checks cover selection changes during scanning,
removed selected files and stale scans after navigation. Selection reset keeps
the waveform viewport and updates region controls and loop status.
Native export dialogs and audible playback were not retested. No Release build
or full suite was run.

## E2: catalogue and curation (deferred epic)

Implement later, only when explicitly requested. How and when to deliver it is
undecided. Break it into small delivery steps when it is scheduled.

| Feature | Intended scope |
| --- | --- |
| Persistent catalogue | SQLite schema with stable sample IDs that do not depend on file paths |
| Indexing | Incremental discovery, header metadata, optional analysis and reconciliation scans in bounded, cancellable jobs |
| Search | FTS5 search over filename, path, tags and notes; duration/channel/rate filters; sorting; saved queries; virtualised result pages |
| Curation | Bulk tags, favourites, ratings, notes and collections without copying files |
| Saved regions | Named regions using M2.2's 64-bit [startFrame, endFrame) selections |
| ZIP entries | Catalogue archive entries from M4 with an archive badge |
| Offline and relinking | Treat disconnected drives as offline; relink moved libraries safely |
| Backups | Consistent catalogue backups and portable curation export |
| Duplicate review | Exact-file hashes on demand, then optional deeper comparison; no automatic deletion |

Keep user curation separate from rebuildable waveform and analysis caches.
SQLite is not a build dependency until this epic is scheduled.

## Desktop workspace

The UI has three main areas: a full-width navigable waveform above a resizable
folder-tree/sample-list split. Open sits beside the Folders heading. Play, Stop
and playback position sit in a transport bar below the waveform, with selection
and loop status. File metadata is shown only in the sample list; the duplicated
details row below the waveform is removed without leaving an empty strip.
Redundant waveform/filename and sample-list/path
headings are removed; the list starts at its Name column header. There is no
global toolbar or Up button.
The details-row removal's incremental Debug app/test build and 487 focused
waveform/menu/dialog/layout checks passed. File-list metadata is unchanged;
playback/selection/loop status and minimum waveform space are retained, with no
blank strip where the details row used to be.
The folder-navigation UI and sample preview are present; M1.1 defines the
opened-path and subfolder-navigation acceptance criteria. Base waveform rendering
and navigation are implemented; E1.1 adds the first editing controls.
M2.2 region selection, selection audition and whole-sample/selection looping are implemented.
E1.1/E1.2 editing/history/export commands use the Sample menu; E1.3 adds fade
dialogs there and E1.5 adds crop to selection. Conversion and remaining precision
tools stay deferred.
The new layout is built in Debug; no Release rebuild or full UI validation suite
is required for this iteration.

## Intended features

| Area | Planned behaviour | Status |
| --- | --- | --- |
| Libraries | Folder-tree browsing with lazy expansion now; multiple roots later; offline drives and relinking in E2 | In progress |
| Indexing | Discovery first, header metadata next, optional analysis later; bounded cancellable jobs; reconciliation scans | Planned (deferred E2) |
| Search | Filename, path, tags and notes; duration/channel/rate filters; useful sorting; saved queries | Planned (deferred E2) |
| Preview | WASAPI play/stop/seek, keyboard audition, safe source switching and whole-sample/selection looping now; device/volume controls later | In progress |
| Waveforms | Session-cached overview, zoom/pan and playback cursor implemented; persistent summaries and sample-level detail later | In progress |
| Regions | 64-bit frame selection, audition and loop implemented (M2.2); named regions in E2; export in E1 | In progress |
| Audio editing | Gain, peak normalise, reverse, shaped fades, crop, silence trim, DC removal, polarity inversion, audition/history and safe new-WAV export | Implemented; conversions and remaining precision tools deferred |
| Export conversions | Sample rate, stereo-to-mono/channel extraction, bit depth and dithering | Planned (E1.4) |
| Curation | Bulk tags, ratings, favourites, notes and collections without copying files | Planned (deferred E2) |
| File operations | Copy/move/rename (M3) removed; not scheduled | Withdrawn |
| Duplicate review | Exact-file hashes on demand, then optional deeper comparison; no automatic deletion | Planned (deferred E2) |
| ZIP browsing | Show ZIPs as browsable folders in the tree; catalogue entries remain deferred to E2 | Implemented |
| ZIP preview | Extract selected WAV to an app-owned temporary directory, then use ordinary playback and waveform code | Implemented |
| Cache management | Generated filenames, size budget, eviction, in-use protection, cancellation and archive-change invalidation | Implemented |
| Recovery | Device and drive-loss handling in M5; offline state, relinking, catalogue backups and curation export in E2 | Planned |
| Distribution | Static native dependencies where practical, dependency audit, licence notices and clean-machine checks | Planned |

## Architecture direction

Start small. Add these boundaries when the corresponding milestone needs them;
do not create empty frameworks in M0.

| Component | Responsibility |
| --- | --- |
| UI | Virtualised browser results, waveform interactions and user commands |
| Catalogue (E2) | SQLite schema, FTS5 search, metadata, stable IDs and user curation |
| Indexer (E2) | Filesystem discovery, reconciliation and background analysis |
| Preview engine | Playback, resampling, output selection and bounded region transport |
| Edit session (E1.1-E1.3 and E1.5 crop) | Bounded audio-edit history, timeline mapping, background analysis/rendering and safe WAV export |
| Sample sources/cache | Resolve local files and ZIP entries to playable files; own temporary cache lifetimes |

Keep the database local even when samples are on network storage. Use short
transactions and a single writer queue. Keep analysis output separate from
user-confirmed metadata.

## Important invariants

- Never modify original audio just to preview, tag or select a region.
- Paths and temporary cache filenames are locations, not permanent sample IDs.
- An unavailable drive is offline, not a deleted library.
- WAVs may be malformed, very long, multichannel or not ordinary 16-bit PCM.
- ZIPs may contain duplicate entry names, encrypted data and hostile size/path
  information. Entry identity cannot be just its display name.
- Apply limits to actual decompression output, not only sizes claimed by an archive.
- Never evict a cached file while playback, waveform analysis or export uses it.
- Waveform region endpoints use [startFrame, endFrame), not pixels or milliseconds.
- Keep filesystem work and database access off the audio callback.
- Preserve UI responsiveness while indexing and rapidly changing selections.

## Deferred decisions

- Set numerical targets for index throughput, search latency, preview latency and
  memory use after measuring a representative collection.
- Revisit the M4 cache budget after measuring representative packs; offline-library pinning is deferred.
- Review JUCE licensing and choose WaveCrate's distribution licence before shipping.
- Decide whether tempo/key/loudness analysis is worthwhile after core browsing works.

## Out of scope

- VSTs, plug-in hosting, plug-in builds and other DAW integration.
- A full audio workstation or effects rack. Audio manipulation is limited to the
  requested E1 delivery steps, with original files preserved.
- Cloud accounts, synchronisation, AI classification and similarity search in the
  initial version.
- Cross-platform support in the first release.
