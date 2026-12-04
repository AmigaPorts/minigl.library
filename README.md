# minigl.library

A 68k MiniGL V29 (ABI 5) library for AmigaOS 3.x and Picasso96.

## Hardware support

| GPU | Status | Driver |
|---|---|---|
| GeForce 8600 GT (G84) | Textured rendering in windows and fullscreen | `nvidia.card` |
| GeForce GTX 960 (GM206) | Textured rendering in windows and fullscreen | `nvidia.card`, with the GTX 960 firmware installed |
| Intel UHD Graphics 620 (Gen9) | In development. Prototype driver rendering is verified on hardware. MiniGL integration is pending. | `intelgfx.card` |

Install `minigl.library` in `LIBS:` and `nvidia.card` in `LIBS:Picasso96/`.
See the [driver installation instructions](https://github.com/AmigaPorts/nvidia.card#readme)
for GTX 960 firmware.

With the AmigaOS toolchain, run `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release`
and `cmake --build build --parallel --target install` to build the library and client SDK.

The [upstream MiniGL sources](https://github.com/SteffenHaeuser/MiniGL_Library_68k)
are pinned in `package-lock.cmake`. MiniGL uses the [Hyperion license](LICENSE).
The NVIDIA driver interface uses [MPL-2.0](LICENSE.MPL).
