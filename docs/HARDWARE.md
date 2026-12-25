# Private hardware protocol

Use an authorized test console with backups. Never modify the main installation,
change clocks or confirm save replacement prompts. Start in title takeover
Application Mode, verify hbmenu visually, press Y and confirm NetLoader before
each nxlink transfer. Use unique remote NRO names to avoid replacing files.
NetLoader can leave copies on SD. Keep captures, hashes and logs local.

1. Build the optional standalone inventory NRO with `make audit`. Run via
   nxlink -s on a trusted LAN and capture the output privately. It walks the
   standard GH3 profile, DLC, achievements and selected installation files,
   including the sys-clk configuration digest. It sends names, sizes and hashes
   back to the nxlink host. Check for COMPLETE and expected file counts.
   This tool assumes the documented default paths. Resolve overrides separately.
2. Boot the normal launcher. Check Ready to Play and Installation Status.
   Exercise refresh and exit, then start again and confirm Launch Game twice with A. Capture the main
   menu, save-load result, difficulty list, Quickplay scores and Downloads.
   An accepted NextLoad alone does not count as game launch.
3. Only on the private test network, `make OUT=build/test EXTRA=-DMEASURE`
   creates a distinct diagnostic variant. Launch only via nxlink from a
   trusted host. It opts the installed port into its local audio and thermal
   probes to the nxlink sender on UDP 28775/28776. It passes the stock study
   controller and GPU flags and selects fresh p2-<tick> log and swap paths
   in sdmc:/switch. No root overrides. The normal build has none of these
   arguments. Keep audio, traces, screenshots and replay data out of Git.
4. Use the existing private study runner for synchronized input, thermal
   cutoff and audio observations. Never run its deployment or configuration
   routines on the primary profile. Do not capture frames during measured
   gameplay. Export swaps on the results screen with L + R + ZL. Check
   guest fresh frames (status 2), PCM continuity, effective clocks and
   display mode. Compare matching intervals only. Repeat under matched
   conditions before making a performance claim.
5. Once idle and outside any save operation, exit the game, return to
   hbmenu and repeat the inventory. Run
   `python3 tools/compare.py before.log after.log > evidence/inventory.json`.
   Review every difference. Do not automatically restore or delete files.

## Graphical checks

Record the initial selection, then move up from Launch Game to About.
Capture every row and use A and B to open and dismiss each panel. A held
through confirmation must never queue a game. Check stick repeat and X.
For diagnostics leave the UI idle at least three seconds before pressing Y.
This ends the graphics session. Inspect the cleanup result before exiting.

For isolated visual failures use
`make OUT=build/errors ENTRY=tests/switch/screens.cpp`.
This separate NRO presents six injected failure states and a disconnected
controller prompt. Down advances and Plus exits. It cannot queue a game or
access installation files. Classify these captures separately from live faults.
