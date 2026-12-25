# Dependency inventory

Local verification used macOS arm64. Font files are bundled with their notices.

|Component|Version used|Role and license|
|---|---|---|
|[libnx](https://github.com/switchbrew/libnx/blob/v4.12.0/LICENSE.md)|4.12.0-1|Linked Switch services, console, pad and SHA-256. ISC, copyright 2017–2018 libnx Authors. Retain the full upstream notice.|
|devkitA64 / GCC|r30-1 / 16.1.0|Cross compiler, GPL-3.0-or-later. Review [runtime exception](https://gcc.gnu.org/onlinedocs/libstdc++/manual/license.html) for linked runtime objects.|
|[newlib](https://sourceware.org/newlib/COPYING.NEWLIB)|4.6.0.20260123|C runtime, per-file notices including BSD-style licenses.|
|binutils / switch-tools|2.46.0 / 1.13.1|Build only. GPL-3.0-or-later and ISC respectively. No bundled default icon.|
|Apple Clang / libc++|21.0.0|Host only. LLVM Apache-2.0 with LLVM exceptions, Apple toolchain terms apply.|
|CMake / Ninja / GNU Make|4.4.5 / 1.13.2 / 3.81|Build only. BSD-3-Clause, Apache-2.0 and GPL respectively.|
|Python|3.13.2 and 3.13.18|Build and test standard library, PSF license.|
|[actions/checkout](https://github.com/actions/checkout/blob/11bd71901bbe5b1630ceea73d27597364c9af683/LICENSE)|v4.2.2 pinned|MIT, CI only. No workflow run in Phase 1.|

External lab tools (sys-botbase, existing private Python test harness, Pillow,
NumPy, nxlink and hbmenu) are not linked or redistributed. No curl,
JSON runtime, ReXGlue or game assets. Build identifiers and digests come from
the local installer release manifest 2026.12.21.2. Before distribution audit
the actual link map, assemble runtime notices, check the CI image and choose
a project license. This local repository does not authorize redistribution.

## Phase 2 graphics

|Component|Version used|Role and license|
|---|---|---|
|[SDL2](https://www.libsdl.org/license.php) with [Switch port](https://github.com/devkitPro/pacman-packages/tree/master/switch/SDL2)|2.28.5-4|Static video and accelerated rendering. Upstream zlib. Review the Switch patch and the inconsistent LGPL recipe label before distribution.|
|[Mesa](https://docs.mesa3d.org/license.html)|20.1.0-5|EGL and glapi. MIT-style and per-file notices.|
|libdrm_nouveau|1.0.1-2|Switch graphics backend. Review upstream MIT-style and port notices per file.|
|[zlib](https://zlib.net/zlib_license.html)|1.3.1|Linked texture decompression, zlib license.|
|[Oswald](resources/fonts/Oswald-OFL.txt) and [Noto Sans](resources/fonts/NotoSans-OFL.txt)|Variable TTF, Google Fonts|Build-time only. Unmodified fonts and full SIL OFL 1.1 notices in resources/fonts.|
|Pillow|13.0.0|Build-time rasterization, HPND. Wheel libraries including FreeType are host-only.|
|SDL2 compatibility layer / SDL3, pkg-config, system zlib|Host preview only|SDL zlib license, pkg-config tool terms, zlib license. No host libraries in the NRO.|

Local portlibs came from the official devkitpro/devkita64 amd64 image,
verified layer sha256:da5be4661c9ac4e389f9e5f939e58bff7d32bc60569fa7c14e849d5246881691.
Only opt/devkitpro/portlibs/switch was extracted to the ignored build tree.
No system SDK replacements. The input pack is user-supplied and kept private.
Build output contains selected transformed UI art. Redistribution remains
pending rights clearance and a review of all linked notices.
