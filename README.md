# minigl.library

A 68k MiniGL frontend for the GeForce 8600 GT on AmigaOS. Applications use
MiniGL V29, ABI 5. The standalone build produces the client SDK and graphics
tests. The NVIDIA backend is in development.

With the AmigaOS toolchain, run `cmake -S . -B build`, `cmake --build build`
and `cmake --install build`.

The [upstream MiniGL sources](https://github.com/SteffenHaeuser/MiniGL_Library_68k)
are pinned in `package-lock.cmake`. MiniGL uses the [Hyperion license](LICENSE).
The NVIDIA driver interface uses [MPL-2.0](LICENSE.MPL).
