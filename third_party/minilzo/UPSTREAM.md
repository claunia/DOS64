# miniLZO

The subset of the LZO real-time data compression library that compresses and decompresses LZO1X, in one source
file. DOS64's btrfs reader decompresses with it the files btrfs keeps compressed with LZO.

| Item         | Value
|--------------|-------
| Package      | miniLZO 2.10, `minilzo-2.10.tar.gz` (SHA-256 `eb4ce543aad19533c83550746e0e9d7bcf716b35a42429e3ba17d60fa0f3e47a`)
| Origin       | https://www.oberhumer.com/opensource/lzo/download/minilzo-2.10.tar.gz
| Upstream     | https://www.oberhumer.com/opensource/lzo/
| Authors      | Markus F.X.J. Oberhumer
| Licence      | GPL-2.0-or-later, by the notice at the top of each file (`COPYING`), which allows it to be used under
|              | GPL-3.0-or-later
| Distribution | Linked into DOS64's btrfs driver
| Imported     | 2026-12-24

| File          | SHA-256
|---------------|---------
| `minilzo.c`   | `489430d9a4290082dc5c2b90bb67822586f985a12353e3a1368e633fa4136dd6`
| `minilzo.h`   | `7a534954bf04e611cd79905ede932c41a2907af461ba532a0f2d2c08463070ee`
| `lzoconf.h`   | `63bf0574a0df2fa703060282cc5cfa60d86e73d11b1a5f2faf261ffe6809f99d`
| `lzodefs.h`   | `7cdc24f7d8762f0908b30f4959442798427af8c01c6d925f5594114a45a2a89e`
| `README.LZO`  | `97aa7ee7a912016329e1360cd00ab4466b998ccde994f778204380feb10bbbb7`
| `COPYING`     | `8177f97513213526df2cf6184d8ff986c675afb514d4e68a404010521b880643`

The release's files that miniLZO is made of, unmodified; its sample program and Makefile are left out. GRUB carries
the same `minilzo.c`, unchanged, for its own btrfs reader.
