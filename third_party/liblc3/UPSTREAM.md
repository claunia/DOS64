# liblc3

Google's liblc3, an encoder and decoder of LC3, the Low Complexity Communication Codec of Bluetooth's LE Audio. DOS64
links its LC3 part into `BTAUDIO.SYS`, which encodes the sound it sends to LE Audio headsets and decodes their
microphones' (D386).

| Item     | Value
|----------|-------
| Package  | liblc3 1.1.3 and eleven commits after it (`v1.1.3-11-gf9c127f`)
| Origin   | https://github.com/google/liblc3.git, commit `f9c127fd35975a0494b9e187589501ee984dc4b6` (2026-10-23)
| Upstream | https://github.com/google/liblc3
| Authors  | Google LLC
| License  | Apache-2.0 (`LICENSE`, SHA-256 `cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30`)
| Imported | 2026-12-23

The library's sources, `src/` and `include/lc3.h` and `include/lc3_private.h`, unmodified: the codec's files, and the
headers of the Arm optimisations that they include, which compile to nothing on x86. Left out: the C++ wrapper, the
Python binding and tests, the tools, the fuzzers, the WebAssembly and Zephyr builds and the conformance reports.

DOS64 builds the files with `LC3_PLUS` and `LC3_PLUS_HR` set to 0, which leaves out LC3plus and its high resolution
modes: LE Audio uses only LC3.