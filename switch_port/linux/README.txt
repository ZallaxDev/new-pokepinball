New Poke Pinball Ruby and Sapphire, for Linux (64-bit, x86-64)
==============================================================

Make the file executable and run it:

    chmod +x pokepinball-linux-x86_64.AppImage
    ./pokepinball-linux-x86_64.AppImage

It needs a graphics card or chip with OpenGL 4.3, and a Linux from 2022 or
later (glibc 2.35: Ubuntu 22.04, Debian 12, Fedora 36, SteamOS 3 or newer).
Nothing has to be installed. Where FUSE is missing, run it with
--appimage-extract-and-run.

On its first run the game asks for your own copy of the game (a .gba file)
and downloads its 3D models. Nothing of the original game comes with it.
Your saves, settings and the files made from the ROM are kept in
~/.local/share/pokepinball (or $XDG_DATA_HOME/pokepinball).

Inside it, under the licences in usr/share/licenses: SDL 2 (zlib licence,
https://libsdl.org), curl (curl licence, https://curl.se), OpenSSL (Apache
2.0, https://openssl.org), zlib (zlib licence) and the AppImage runtime
(MIT, https://github.com/AppImage/type2-runtime).
