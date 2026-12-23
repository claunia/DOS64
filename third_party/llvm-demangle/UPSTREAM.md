# llvm-demangle: LLVM's Itanium C++ demangler

LLVM's Itanium demangler, which DEBUG compiles in to show C++ names demangled (D379), copied as libc++abi keeps a copy
of its own, so that DEBUG and its tests do not need the whole llvm-project submodule checked out. DEBUG's
`apps/debug/demangle.cpp` calls its `llvm::itaniumDemangle()` through a C interface. The Microsoft demangler is not
taken.

| Item         | Value
|--------------|-------
| Package      | LLVM 23.1.8, `llvm/include/llvm/Demangle` and `llvm/lib/Demangle/ItaniumDemangle.cpp`
| Origin       | The llvm-project submodule, `third_party/llvm-project`, at 8bd1f7f0e77138b8a5a310dd1d74e74510aa32a3
| Copyright    | The LLVM Project contributors
| Licence      | Apache-2.0 WITH LLVM-exception: `LICENSE.TXT`
| Distribution | Compiled into DEBUG.EXE
| Imported     | 2026-12-23
| Changes      | None. `include/llvm/Config/llvm-config.h` is DOS64's, an empty stand-in for the header LLVM's build makes

The files, unmodified:

| File                                      | SHA-256
|-------------------------------------------|---------
| `lib/Demangle/ItaniumDemangle.cpp`        | `286eb7903b559ee91cdd9c63e1caebb784f7d80f23ea8b570b77006245013fdc`
| `include/llvm/Demangle/Demangle.h`        | `52a8a91ff22dfa62d50404a2a41d7ca171115be645eea25057fbca9ab47287cd`
| `include/llvm/Demangle/DemangleConfig.h`  | `e56152ca1876a6af1a90b4b1986d72c2bff46fd30967fe0b4c445fe204a0e67a`
| `include/llvm/Demangle/ItaniumDemangle.h` | `6a23341581e2eefaddbb273a557d3221301cbd3f7b0495ac2fc7e7d8c9a6b9e8`
| `include/llvm/Demangle/ItaniumNodes.def`  | `b9893d1081587ede7503e70049ecb93f9bedf3e41836e3c6df2691a9096a7ae1`
| `include/llvm/Demangle/StringViewExtras.h`| `7bbf7bc462ea8e17c574137cc4a62f146f7c6bf4aa25563df001feca5d8e235c`
| `include/llvm/Demangle/Utility.h`         | `da2d7d81f40b744ce80a23c00d91a165de9442e04456ab2c543787b42fa74315`
| `include/llvm/Demangle/README.txt`        | `8743f9dde7dbd211746bd659d3a25007a9dec42ee884c2492d7f681a63f4b9a2`

To update it, copy the same files from the submodule's `llvm/include/llvm/Demangle` and `llvm/lib/Demangle` when the
submodule moves, and change this file.