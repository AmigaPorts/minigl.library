# minigl.library

A 68k MiniGL V29 (ABI 5) library for AmigaOS 3.x. It uses `nvidia.card` to
render textured triangles on the GeForce 8600 GT and GTX 960. Applications
can render to a Picasso96 window or fullscreen.

Install `minigl.library` in `LIBS:` and `nvidia.card` in `LIBS:Picasso96/`.
See the [driver installation instructions](https://github.com/AmigaPorts/nvidia.card#readme)
for GTX 960 firmware.

With the AmigaOS toolchain, run `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release`
and `cmake --build build --parallel --target install` to build the library and client SDK.

The [upstream MiniGL sources](https://github.com/SteffenHaeuser/MiniGL_Library_68k)
are pinned in `package-lock.cmake`. MiniGL uses the [Hyperion license](LICENSE).
The NVIDIA driver interface uses [MPL-2.0](LICENSE.MPL).
