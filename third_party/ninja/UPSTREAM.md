# ninja

The ninja build system, which runs the build files CMake and other generators write, with the commands they give
and the dependencies compilers report. DOS64 builds it with the SDK, with DOS64's port of it, and installs it in
`\DEV\BIN` as `NINJA.EXE`.

| Item     | Value
|----------|-------
| Package  | ninja 1.13.2, the release's source archive `v1.13.2.tar.gz` (SHA-256
|          | `974d6b2f4eeefa25625d34da3cb36bdcebe7fbce40f4c16ac0835fd1c0cbae17`)
| Origin   | https://github.com/ninja-build/ninja/archive/refs/tags/v1.13.2.tar.gz
| Upstream | https://ninja-build.org/
| Authors  | Evan Martin and the ninja contributors
| License  | Apache-2.0 (`COPYING`)
| Imported | 2026-12-18

The release's contents, unmodified, with the lexers it generates with re2c already made. DOS64's changes are patches
applied to a copy of it when building.