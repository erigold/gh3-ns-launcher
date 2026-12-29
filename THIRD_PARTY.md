# Third-party dependency inventory & license notices

GH3-NS Launcher (`1.0.0`) is licensed under the **GNU General Public License v3.0 (GPL-3.0)** (see `LICENSE`).
The Launcher contains **zero proprietary game content** (no XEX, no game assets, no recompiled game code, no commercial songs).

## Linked Switch runtime dependencies

| Component | Version used | Role and license |
|---|---|---|
| [libnx](https://github.com/switchbrew/libnx/blob/v4.12.0/LICENSE.md) | `4.12.0-1` | Horizon OS services, pad, sockets, `csrng`, TLS (`ssl`), `envSetNextLoad`, SHA-256. **ISC** (Copyright 2017–2018 libnx Authors). |
| [SDL2 (Switch port)](https://www.libsdl.org/license.php) | `2.28.5-4` | 2D accelerated UI rendering. **zlib license** (Switch port via devkitPro pacman-packages). |
| [Mesa](https://docs.mesa3d.org/license.html) | `20.1.0-5` | EGL and glapi static libraries. **MIT** and per-file notices. |
| libdrm_nouveau | `1.0.1-2` | Switch graphics backend. **MIT**-style notices. |
| [libcurl](https://curl.se/docs/copyright.html) | `7.69.1` | HTTPS-only manifest & update downloads (`CURLPROTO_HTTPS`, strict TLS peer/host verification via Horizon native `ssl` service, `CURLOPT_PROXY=""`). **curl/MIT license**. |
| [zlib](https://zlib.net/zlib_license.html) | `1.3.1` | Texture pack & custom-song ZIP DEFLATE decompression with strict size/CRC guards. **zlib license**. |
| [newlib](https://sourceware.org/newlib/COPYING.NEWLIB) | `4.6.0.20260123` | C runtime library. Per-file BSD/permissive notices. |
| GCC / libstdc++ (`devkitA64`) | `r30-1 / 16.1.0` | Cross-compiler & runtime under **GPL-3.0-or-later with GCC Runtime Library Exception 3.1**. |

## Build-time & font assets

| Component | Version / Source | Role and license |
|---|---|---|
| [Oswald](resources/fonts/Oswald-OFL.txt) & [Noto Sans](resources/fonts/NotoSans-OFL.txt) | Variable TTF (Google Fonts) | Rasterized at build time into the UI sprite pack; full **SIL OFL 1.1** notices retained in `resources/fonts/`. |
| Pillow | `13.0.0` | Build-time texture/font rasterization only (not linked in NRO). **HPND**. |
| CMake / Ninja / GNU Make / Python / binutils / switch-tools | Build toolchain only | Build & host test tooling only (not redistributed in NRO). |

## Security notes on linked dependencies

- `libcurl 7.69.1` (devkitPro Switch portlibs) is constrained to HTTPS-only (`CURLPROTO_HTTPS` on both initial request and redirects), strict TLS certificate & hostname verification (`CURLOPT_SSL_VERIFYPEER=1`, `CURLOPT_SSL_VERIFYHOST=2`), `CURLOPT_PROXY=""` (blocking SOCKS/proxy vectors such as CVE-2023-38545), HTTP `GET` only, no cookies/auth, and mandatory exact SHA-256 + byte-size + NRO/NACP header verification before replacing any file.
- `zlib 1.3.1` is current; ZIP extraction enforces archive/entry/total size caps, symlink rejection, path traversal rejection, and exact CRC-32 + uncompressed byte counts.
- UI artwork is authored independently for GH3-NS Launcher and contains no Activision / Neversoft game assets.
