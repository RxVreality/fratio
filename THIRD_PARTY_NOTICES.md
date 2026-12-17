# Third-party notices

Fratio's own code is under the MIT license in [LICENSE](LICENSE). It also uses or includes the work below.

On the Frame, Fratio uses the cairo, Pango, xcb, Vulkan and Python that come with SteamOS, and the OpenVR loader that comes with SteamVR. None of those are included in the download.

## AnyAspectRatio catalog

https://github.com/TLin-Y/AnyAspectRatio-Decky

`app/games.json` includes entries made from AnyAspectRatio's catalog of aspect-ratio fixes (`defaults/catalog.json`, catalog 2.4.1) by `app/tools/import_anyaspectratio.py`.

```
MIT License

Copyright (c) 2026 TLin-Y

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

The fixes themselves are not included. When someone picks a shape for one of these games, Fratio downloads that fix from [SteamAnyAspectRatioMods](https://github.com/TLin-Y/SteamAnyAspectRatioMods), pinned to one commit and checked against its checksum. Each fix is its author's work under its own license, named on the game's entry in `games.json` and shown in the app: TLin-Y (MIT), Lyall (MIT), p1xel8ted (GPL-3.0), m.vico (CC BY-NC-ND 4.0), and a few others whose terms are on the fix's own page.

## Hollow Knight Ultra-Wide and BepInEx

`app/mods/hollow-knight/` and `frame/pkg/` contain p1xel8ted's Hollow Knight Ultra-Wide v0.1.2 (GPL-3.0), BepInEx 5 (LGPL-2.1) and BepInEx Configuration Manager (LGPL-3.0), repacked unchanged except for one line in the native Linux build's launcher. The license texts, the sources and the change are in [app/mods/hollow-knight/](app/mods/hollow-knight/).

## PCGamingWiki

https://www.pcgamingwiki.com/

The ultrawide ratings and engines in `app/support.json` come from PCGamingWiki, whose content is available under [CC BY-NC-SA 3.0](https://creativecommons.org/licenses/by-nc-sa/3.0/). That file is shared under the same license, not MIT.

## UTMTFTM

https://github.com/RxVreality/UTMTFTM

`app/src/vkupload.cpp` and `app/src/overlay_upload.h` come from UTMTFTM, by the same author.

```
MIT License

Copyright (c) 2026 The UTMTFTM contributors
```

The rest of the license text is the same as Fratio's [LICENSE](LICENSE).

## OpenVR SDK 1.23.7

https://github.com/ValveSoftware/openvr

`app/third_party/openvr/openvr.h` is used to build Fratio, and `app/third_party/openvr/lib/linuxarm64/libopenvr_api.so` only to link it on a build machine. On the Frame, Fratio loads SteamVR's own copy.

```
Copyright (c) 2015, Valve Corporation
All rights reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
this list of conditions and the following disclaimer in the documentation and/or
other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its contributors
may be used to endorse or promote products derived from this software without
specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

## Steam's lists

`app/support.json` also lists which games Steam rates Verified or Playable on the Steam Frame, and the board looks up game names from Steam. Steam and Steam Frame are trademarks of Valve Corporation. Fratio isn't made by or connected with Valve.
