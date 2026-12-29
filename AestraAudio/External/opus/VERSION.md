# Vendored: Opus decoding (BSD, see each COPYING)

Used by `src/IO/OggDecoders.cpp` to open `.opus` files.

| Library | Version | Source | SHA-256 of the archive |
|---|---|---|---|
| libopus | 1.5.2 | https://downloads.xiph.org/releases/opus/ | 65c1d2f78b9f2fb20082c38cbe47c951ad5839345876e46941612ee87f9a7ce1 |
| opusfile | 0.12 | https://downloads.xiph.org/releases/opus/ | 118d8601c12dd6a44f52423e68ca9083cc9f2bfe72da7a8c1acb22a80ae3550b |
| libogg | 1.3.6 | https://downloads.xiph.org/releases/ogg/ | 83e6704730683d004d20e21b8f7f55dcb3383cdf84c0daedf30bde175f774638 |

Copied files only, unmodified: the sources a decoder links, and the headers those include. No encoder, no network
reading, no per-CPU code. `ogg/include/ogg/config_types.h` is ours: upstream generates it at configure time.
To update: replace the files from a new release and update this table.

`../stb/stb_vorbis.c` (1.25, public domain, https://github.com/nothings/stb) opens `.ogg` files, unmodified.
