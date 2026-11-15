# CMake toolchain status

**DISC target toolchain status: BLOCKED.** There is intentionally no selectable DISC `.cmake` toolchain file yet.

CMake supports generic cross-compilation through a toolchain file, compiler, system identity and optional sysroot. Those mechanics are documented in the [CMake toolchain manual](https://cmake.org/cmake/help/latest/manual/cmake-toolchains.7.html) and [`CMAKE_SYSROOT`](https://cmake.org/cmake/help/latest/variable/CMAKE_SYSROOT.html). They do not establish Sorane's DISC compiler, ABI, libc, loader, sysroot, target libraries or license rights.

The current evidence and required manifest are in [`docs/s3/toolchain-evidence.md`](../../docs/s3/toolchain-evidence.md) and [`toolchain-evidence-template.json`](../../docs/s3/toolchain-evidence-template.json). Do not create or consume a target profile until those facts are supported by lawful, revision-specific evidence and reviewed. In particular, do not copy `-march`, `-mabi`, endian, FPU or NaN flags from a generic MIPS reference, a chip specification, or the historical project README suggestion.

No target CMake configuration has been attempted. `CMakeLists.txt` and `config/lv_conf.h` remain unchanged. A future target build needs a separately reviewed issue and a fail-closed contract gate; a host CMake build or local compiler query is not target ABI verification.
