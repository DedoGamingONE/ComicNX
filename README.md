ComicNX
=
NSFW comic-browser for your Nintendo Switch.

Revival
=
This repository is a fork of the original, now-archived [ComicNX](https://github.com/HookedBehemoth/ComicNX) by __HookedBehemoth__. It is being revived on the modern [devkitPro](https://devkitpro.org/) toolchain (devkitA64 + libnx) so the project can be maintained and built again, with the original work, credit and GPLv2 licensing preserved.

The legacy `nhentai.net/api/galleries/*` endpoints were retired by e-hentai (HTTP 403 "Use new API"), which broke the homepage (issue #11). The parser now speaks the [nhentai v2 API](https://nhentai.net/api/v2/docs): reshaped list/search/tagged endpoints plus a lazy gallery-detail fetch (`/api/v2/galleries/{id}`) when a comic is opened, extension-derived file types with WEBP support, and cover images from the thumb CDN hosts. Anonymous API access works today; if its rate limits tighten, drop an API key into `sdmc:/switch/ComicNX/api_key.txt` and it will be sent as the sanctioned `Authorization: Key *** header.

Licensing
=
This software is licensed under the terms of the GPLv2.

Credits
=
* __HookedBehemoth__ for the original [ComicNX](https://github.com/HookedBehemoth/ComicNX) project.
* __switchbrew__ for the [libnx](https://github.com/switchbrew/libnx) project and the extensive [documentation, research and tool development](http://switchbrew.org) pertaining to the Nintendo Switch.
* __devkitPro__ for the [devkitA64](https://devkitpro.org/) toolchain and libnx support.
* __atlasnx__ for [Swurl](https://github.com/AtlasNX/Swurl) and [some util methods](https://github.com/AtlasNX/Kosmos-Updater/blob/master/source/FileManager.cpp#L58)
* __XorTroll__ for [Plutonium](https://github.com/XorTroll/Plutonium/)
