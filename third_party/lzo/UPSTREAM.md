# LZO

The LZO real-time data compression library, with all its algorithms. The SDK's optional package LIBLZO is built from
it.

| Item         | Value
|--------------|-------
| Package      | LZO 2.10, `lzo-2.10.tar.gz` (SHA-256
|              | `c0f892943208266f9b6543b3ae308fab6284c5c90e627931446fb49b4221a072`)
| Origin       | https://www.oberhumer.com/opensource/lzo/download/lzo-2.10.tar.gz
| Upstream     | https://www.oberhumer.com/opensource/lzo/, which publishes releases and no repository
| Authors      | Markus F.X.J. Oberhumer (`AUTHORS`)
| License      | GPL-2.0-or-later (`COPYING`); its author sells other licenses
| Distribution | A static library in a package of its own, which nothing of DOS64 links
| Imported     | 2026-12-31

The release's library, headers and documentation, unmodified. Its Autotools and CMake builds, its assembly for 32-bit
x86, its tests and examples, and miniLZO, which is in `third_party/minilzo`, are left out.