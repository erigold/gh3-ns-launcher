# Phase 1 closeout · 2026-12-25

**CONDITIONAL GO for a separately authorized UI prototype.** The launch
dependency is demonstrated. Performance parity remains open. No Phase 2 work
or remote operation took place.

## Confirmed

* macOS arm64 Release and ASan/UBSan passed three CTest groups each.
  GCC 16.1.0 and libnx 4.12.0 produced the same 270,392-byte NRO from
  separate output directories and an exported Git tree. ELF and NRO layout
  checks passed. SHA-256
  `4a01e5c8751ad4957ed52f974e0c9ffe36d926d119b3cca98208ba1d9c58f36b`.
* In hbmenu 3.6.1 with nx-hbloader 2.4.5, title takeover and nxlink,
  the normal NRO showed Application Mode and NextLoad, refreshed with X,
  returned to hbmenu with B and +, and launched the installed stable NRO
  with A. Separate builds used a nonexistent filename and forced the
  availability adapter to false. Both stayed interactive on A and exited
  with +. No real loader lacking NextLoad was available.
* The only normal argument is the absolute NRO path passed to envSetNextLoad.
  Hashing files are closed before queuing. Console teardown and normal return
  follow acceptance. No launcher background worker or network service remains.
  Game boot, save-load success, existing scores and Downloads were observed.
  Instrumented logs confirm the installation-relative user root and seven
  merged songs from seven packages. Direct in-process inspection of argv[0]
  and a memory teardown trace were not performed.
* The separate measurement build SHA-256 was
  `9dc3f5921f00cc14779a7c1b74cf01e259bc1a310ff7f3b2fed251f4b6835a4b`.
  It selected the port's existing diagnostic options. It did not override the
  content or profile roots. The first telemetry preflight ended before a
  thermal sample arrived. Several automated Quickplay attempts failed near
  21–23 percent. After relaunch, an attempt reached 83 percent. Those attempts
  are excluded from complete-song metrics. A retry with T16C inputs sent
  105 ms earlier than the original host schedule completed Hit Me With Your
  Best Shot on Easy, five stars, 62,029 points, 99 percent and a 240-note streak.
  There were no screenshot requests inside the successful measured interval.
  Audio verification used the port's PCM probe. Speaker output and physical
  controller feel were not independently assessed.
* Inventory covered the game NRO, TOML, XEX, three save files, 63 files in
  seven DLC packages, seven catalog files, achievement state and sys-clk
  configuration. All 78 SHA-256 values matched before, between sessions and
  after play. The result screen was left without entering initials or saving
  a score. The game wrote logs, telemetry and runtime cache data outside the
  protected set. NetLoader can leave uniquely named test NROs on the SD.
  The launcher opened no files for writing. The console returned to hbmenu.

## Performance evidence

The existing stock study analyzer used status 2 fresh frames from first to
last note. The Switch reported 1280×720 handheld and 48 stock clock samples
at 1020.0 / 460.8 / 1331.2 MHz. The swap file contained 13,460 records without
overflow. Independent recount and SHA-256 readback confirmed the measurement.

|Metric|Complete run|
|---|---|
|Active interval|167.121 seconds|
|Fresh frames / requests|5,001 / 5,014|
|Fresh FPS|29.924|
|Frame interval p50 / p95 / p99|33.334 / 33.501 / 33.634 ms|
|Maximum / gaps over 50 ms / at least 100 ms|67.286 ms / 13 / 0|
|Worst rolling second / 1 percent low|27 / 23.64 FPS|
|Active PCM packets / missing frames / reported underruns|7,834 / 0 / 0|
|PCM offset vs historical recording|−7.62 ms at all seven checks, zero observed change|
|Rejected packets in the full collector session|21|

The historical port report in docs/sessions/2026-12-20-stock-30fps-release.md
records 29.918–29.960 FPS for the same song in post-fix combined4 runs.
This run is inside that range and 0.076 FPS below 30. The 29.900 aggregate
gate covers four songs. A single successful retry cannot satisfy it. Venue,
input timing, build, profile and prior play differ or lack matching controls.

## Excluded, hypotheses and pending work

* Excluded for the observed installation — a missing game path, unavailable
  loader, loss of the checked save or DLC files, and an inability to reach
  Quickplay. The result is specific to this console and build.
* Hypothesis — replay timing or session state contributed to earlier failures.
  Existing installer language tests also recorded 21–22 percent failures.
  No cause or launcher regression can be inferred without matched direct
  hbmenu controls. No shader investigation was performed.
* Pending — repeat matched direct and chained runs with identical input,
  venue, clocks and initial conditions, complete the historical four-song
  battery and review rejected packets. No PERF PASS. Dock, other models,
  human controller tests and remote CI remain unverified.
* The initial inventory helper completed its stream but a system error screen
  followed. Later runs used a dedicated socket stream and drain time and
  returned to hbmenu. The first large telemetry transfer was truncated and
  discarded. A repeated transfer and independent digest verification passed.
  Preserve stderr separately. The original error cause remains unconfirmed.

Private screenshots, telemetry, transfer logs and inventories are indexed
in the ignored evidence/report-index.md. No game content is committed.
