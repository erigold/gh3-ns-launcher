# Phase 2 · Graphical interface and navigation

Local branch `feature/graphical-interface` from
`1bc00f64799aa13af27a46d8f6f0536eab06f003`. All paths to evidence are
relative to the ignored local evidence directory. No remote, publication,
game payload, configuration tool or automatic updater is part of this phase.

## CONFIRMADO · Build and design

* macOS arm64, C++17, devkitA64, libnx and the portlibs in
  [THIRD_PARTY.md](../THIRD_PARTY.md). Two separate target builds were
  byte-identical. Both the project validator and port NRO checker accepted
  the normal 9,007,160 byte NRO. See p2/verify.log.
* Normal SHA-256 `ca75d8d1c2f14117f79c23721dac6c4da70bac36addc9b78cc42da82838341ad`.
  Measured variant `a118eb1382a5c62c18a9b4ab8c7ea74644a9194e473c2916bc05ceef01ae5da4`.
  Never use the measured variant for normal play.
* CTest passed 5/5 with ASan and UBSan. Coverage includes core lifecycle,
  service failures, exact launch arguments, navigation, focus, repeat,
  simultaneous input, reconnect with held A, translation keys, inventory
  validation, malformed binaries, partial texture packs and 17 desktop frames.
  An initial host SDL compatibility loader stall was resolved by adding
  the library search path to the macOS preview executable.
* Before integration an isolated SDL 2.28.5 test drew an animated bar for
  210 presents, destroyed its texture, renderer and window, called SDL_Quit,
  checked SDL_WasInit(0) and re-entered through NextLoad with a marker.
  See screens/1798238486758234000 frames 006–007 and build/probe/probe.cpp
  in the local build tree. Probe SHA-256
  `e3a90ff2b7b16b517b5323e18a17dd660301cdb867ed8610fb21cbe0bcfe030d`.
* SDL accelerated rendering with present vsync was sufficient. The logical
  canvas is 1280×720 with proportional scaling and linear sampling. Dock
  output can involve system scaling. No native 1080p rendering claim.
  Text is rasterized at build time from the validated English catalog.
  No live font handles or font library are needed on Switch. The texture
  payload decodes to 8,356,944 RGBA bytes before driver overhead. One
  temporary buffer is freed per upload. Every dispatch first checks the
  two hashes, DATA directory, application mode and loader capability. It
  then destroys textures, renderer, window and SDL, checks handles and
  SDL_WasInit(0), and refuses to queue on a failed cleanup check.

## CONFIRMADO · Visual comparison and controls

The handheld capture set is screens/1798239138061775000. Frame 001 shows
the landing page. Pairs 002–003 through 016–017 show selection and detail
for About, Backup & Restore, Achievements, Updates, Custom Songs, Settings,
Installation Status and Launch Game in that order. Frame 018 returns to
the first row. See the local contact sheet p2/1798239138061775000.jpg.

Compared with 00_reference/mockup_reference.png, the dark distressed
background, yellow pick, angled red selection, paper, tape, separators,
button glyphs and split layout are retained. Eight English rows replace
the five reference rows. The tighter spacing keeps About above the footer.
The red highlight and white pick edge remain legible against the background.
The modal shade preserves context and the About credits fit inside the
paper. JPEG softening is visible at small type sizes. The original GH3-NS
wordmark and fretboard drawing avoid importing game or platform logos from
the reference. Status reports measured checks instead of mock profile,
resolution or controller claims. Five prototypes show Coming Soon.
Nine-slice panels and three-slice bars would preserve corners at arbitrary
sizes but repeat torn edges. Fixed logical sizes only require two panel
shapes and one selection width. Whole images preserve continuous grain.

D-pad up wrapped and visited all eight entries. A opened panels and B
retained focus. A second distinct press was needed to queue. A 620 ms
virtual left-stick hold advanced three rows (frames 001–002 under
screens/1798239199264634000). Repeat starts at 370 ms with 130 ms intervals
and analog hysteresis. All console input here was via sys-botbase on
physical hardware. Disconnect cancels confirmation, retains selection
and requires neutral before rearming. Host tests exercise this state change.

## CONFIRMADO · Handheld UI measurements

Frame 003 under screens/1798239199264634000 shows the end-of-session
readout. The initial graphical build used for the full tour preceded a
guard against A with both vertical directions pressed. Layout, rendering
and instrumentation were unchanged. Plus exited diagnostics to hbmenu.

|Measurement|Observed|
|---|---|
|First 3,600 inter-present intervals|60.032 FPS|
|Mean / nearest-rank p95 / p99|16.658 / 16.771 / 16.815 ms|
|Initialization through renderer / texture decode and upload|137.2 / 171.5 ms|
|Entry to first connected present, including SD verification|3,153.1 ms|
|Detection to present return over 11 selection changes|16.650 ms mean|
|Idle main thread over first uninterrupted 3 s|2.53% of one core|
|Allocated heap / OS process accounting before teardown|125.01 / 3,281.11 MiB|
|CPU / GPU / EMC at readout|1,020 / 460.8 / 1,331.2 MHz|
|Resources released|Yes|

These are CPU-side present intervals, not optical latency or GPU timings.
The idle measurement uses thread ticks and excludes other threads. The
process figure includes the large libnx heap reservation. Neither counter
is a GPU residency or peak memory measurement. No clock writes were made.

## Integration protocol

The console ran hbmenu 3.6.1 / nx-hbloader 2.4.5 in Application Mode.
A used a unique nxlink sibling filename in the installed directory. B
queued the installed absolute path via NextLoad. Both targeted identical
65,734,710-byte game code with SHA-256
`cdc70107d79b70643365ddf0d8527a2b7cbca4c5e99371ada88fcbad76d976d7`.
Both used the installed TOML, no root overrides, GPU boost false, GPU
override 0, alternate guitar and Xbox layouts false, matching audio and
thermal probes and distinct telemetry destinations. The measured variant
only changes arguments passed to the game. The normal build uses the
absolute path alone. Private scripts are direct2.py, paired.py and lab2.py.

A first direct setup with longer mirrored options in a different directory
failed before gameplay (screens/1798238533911339000/003). The shorter
same-directory A boot is screens/1798238666018373000. B is
screens/1798239234335364000, including the verified UI, confirmation,
game startup, successful load, main menu and Quickplay. The Quickplay
score list retained the prior score. StudyRunner used the same Easy chart,
T16C schedule and fixed Phase 1 host offset of −105 ms in both arms.
Physical controller timing was untouched. No replay tuning was performed.

The port analyzer counts fresh status-2 frames from first through last
note. A1 completed with 36,882 points. B1 failed near 40% (p2/B1/screen-002.jpg)
and was excluded. Failure checks used audio correlation and a screen
capture after suspected loss. No screen polling during successful intervals.

## CONFIRMADO · Descriptive A/B

B2 completed on Retry Song. Screens p2/A1/screen-003.jpg and
p2/B2/screen-010.jpg confirm both result screens. Both game logs report
seven DLC packages and seven merged songs with rebuilt and removed false.
The captures in p2/A1 and p2/B2 include the stock analyzer output
metrics.json. `python3 tools/pair.py evidence/p2/A1 evidence/p2/B2`
independently checks the two swap streams and reproduces p2/pair.json.

|Metric|Direct A1|Graphical B2|
|---|---:|---:|
|Easy score / notes hit / streak|36,882 / 89% / 52|59,122 / 97% / 227|
|Handheld 720p stock clock samples|27|39|
|CPU / GPU / EMC MHz|1020 / 460.8 / 1331.2|1020 / 460.8 / 1331.2|
|Swap records in file / overflow|7,741 / 0|11,158 / 0|
|Active seconds / requests|167.121 / 5,014|167.121 / 5,014|
|Fresh frames / FPS|5,003 / 29.936|4,997 / 29.900|
|Mean / p95 / p99 ms|33.407 / 33.487 / 33.617|33.447 / 33.532 / 33.665|
|Maximum ms / gaps over 50 ms / at least 100 ms|66.875 / 11 / 0|67.178 / 17 / 0|
|Worst second / 1% low FPS|27 / 24.42|27 / 22.13|
|Maximum host dispatch delay ms|9.872|6.170|
|PCM packets / missing frames|7,806 / 28,668|7,830 / 3,072|
|Rejected collector packets / game underruns|286 / 0|98 / 0|
|Offset at seven audio checks|−4.75 ms|−6.50 ms|
|Initial SoC temperature °C|37.7|40.8|

B2 delivered six fewer fresh frames (−0.036 FPS). Its low-percentile
result was also lower. Both streams showed stable sampled audio offsets,
but gaps prevent certifying continuous sound. The speakers were not
monitored. The historical same-song range was 29.918–29.960 FPS and
Phase 1 measured 29.924. B2 falls below that range. A single pair with
different starting temperatures, players on screen, hit rates and retry
history cannot establish a regression or equivalence. The venue was not
locked. The historical combined4 gate is 29.900 FPS over four songs and
799.437 seconds. The B1 failure and lack of venue control rule out a
representative matched battery here. No PERF PASS.

## CONFIRMADO · Failure screens

A separate fixture binary was built from tests/switch/screens.cpp.
Its SHA-256 is `7462490e1d0a9db520065a7340f401f9697bb5f8a62ba20ad459c1d115e37924`.
See screens/1798239651794162000 frames 022–028 and p2/errors.jpg. All
seven were rendered on the console with injected states. The labels and
icons fit the paper panel. Neither actual file corruption nor removal
was necessary. A real post-teardown loader rejection would use a short
libnx message because SDL is already closed. Plus returned to hbmenu.

## CONFIRMADO · Normal build

The normal NRO was also sent directly from build/switch and launched
without study arguments. See screens/1798239747665646000. Frames 004–005
show readiness before and after X. Holding A for 850 ms opened confirmation
without dispatch (006). Detaching the virtual controller did not reproduce
total input loss (007). Input resumed and B dismissed the panel. Down and
up changed selection (010–011), then two presses launched the game
(012–027). screens/1798239834909779000 shows Quickplay and Downloads.
screens/1798239850277798000/003 shows all seven custom songs and previous
scores. The normal-build check ended at the song list without starting
another chart or committing results.

## Integrity scope

Read-only SHA-256 walks covered the installed game NRO, TOML, default.xex,
three saves, 63 package files, seven catalog files, achievements and
sys-clk configuration. p2/before.log retains the initial records after
removing an interleaved nxlink stderr diagnostic from a path. The raw
stream is screens/1798238332047903000/switch-send.log. All baseline
values also matched Phase 1. Subsequent transfers isolated stderr.
p2/checkA.json and p2/inventory.json compare the initial state to the
direct and measured sessions respectively. Both report 78 unchanged files.
The launcher opens game files only for reading. Game logs, cache activity,
private telemetry and uniquely named nxlink staging files are outside this
set. Copies may remain on the SD, including a sibling NRO for A.
No cleanup, restore or replacement of installation files was performed.

**INTEGRITY PASS** — p2/final-inventory.json confirms all 78 SHA-256
values still match after the normal run. Final raw inventory and hbmenu
return are screens/1798239862455701000/switch-send.log and screen-014.jpg.

## Decision

* **CONFIRMADO** — BUILD PASS, HOST TEST PASS, HARDWARE PASS and UI PASS
  for the tested handheld path. RESOURCE CLEANUP PASS for explicit handles
  and SDL subsystems. LAUNCH GAME PASS on normal and measured builds.
  GAMEPLAY PASS for a full automated song with audio probe evidence.
* **DESCARTADO** — a blanket SDL incompatibility with NextLoad, missing
  game data required for the tested song, and loss of the seven detected
  custom packages in these sessions.
* **HIPÓTESIS** — replay variability or initial scene state may explain
  the failed attempt or influence the measured gap. The direct setup
  error could involve argument size or location. Neither cause is proven.
* **PENDIENTE** — INPUT PASS is limited to automated controls and host
  state tests. Verify total physical disconnect and reconnect, controller
  feel, dock scaling, audio continuity and a representative combined4 pair.
  Review runtime notices and artwork rights before any publication.
  Remote CI was not run. No additional shader work was undertaken.

**CONDITIONAL GO for Phase 3** subject to explicit approval and the above
reservations. Phase 3 has not started.
