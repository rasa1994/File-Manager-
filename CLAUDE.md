# CopyFinder (FileManager) — modernization engagement

## What this is
Windows console app: duplicate-file finder/deleter, bulk renamer, filename search.
Single MSBuild project today: `CopyFinder.sln` / `CopyFinder/CopyFinder.vcxproj`.
Logic + UI currently live in one C++20 module, `CopyFinder/CopyFinderModule.ixx` (~556 lines),
covering domain model, global mutable state, business logic, and a blocking `std::cin` menu loop.
Tests: GoogleTest via vcpkg manifest (`CopyFinder/vcpkg.json`), in `CopyFinder/Tests.cpp`.

## Toolchain facts (as of 2026-07-25 audit, confirmed while building dev/00)
- Installed: VS "18" (2026), MSVC 14.51.36231. No v143 (VS2022) toolset present.
- The repo as checked in was pinned to `PlatformToolset=v143` and `LanguageStandard=stdcpplatest`
  — did **not** build out of the box on this machine (MSB8020). Fixed by moving to CMake (below).
- CMake 4.3.1, Ninja 1.13.2, clang-format/clang-tidy 22.1.3, and vcpkg (2026-05-27 build) are all
  bundled with the VS install but **not on PATH**:
  - CMake/Ninja: `...\VC\vcpkg`-sibling path
    `Common7\IDE\CommonExtensions\Microsoft\CMake\{CMake\bin,Ninja}`
  - clang-format/clang-tidy: `VC\Tools\Llvm\x64\bin`
  - vcpkg: `VC\vcpkg\vcpkg.exe`, embedded baseline commit `e03dc9b29710050cd1018bc5674688108658d327`
    (used as `builtin-baseline` in `vcpkg.json` for reproducibility)
  - To build from a plain shell: run `VC\Auxiliary\Build\vcvars64.bat` first (sets up `cl.exe`),
    set `VCPKG_ROOT` to the bundled vcpkg path above, then prepend the CMake/Ninja bin dirs to
    `PATH`. Opening the folder in VS or using "Developer PowerShell for VS 2026" does this
    automatically.
- No CI, no clang-format, no clang-tidy enabled, no CMake, no vcpkg baseline pin — none of this
  was a project convention to preserve; it was the starting gap dev/00 fixed.

## Engagement rules (binding for every branch in this modernization effort)
- One branch at a time. Do not chain branches or start the next one without explicit go-ahead.
- Build and tests must be green before every commit.
- Stop after each branch and wait for review before continuing.
- Every branch must stand alone and be revertible on its own — no branch may depend on a later
  branch to compile or pass tests.
- Notify the user when a branch is done, or whenever a decision is needed that isn't already
  settled below.
- Do not add speculative abstractions, fallbacks, or error handling for cases that can't occur.
  No half-finished implementations.

## Decisions locked in with the user
- **Build system**: introduce CMake (+ vcpkg manifest via `CMakePresets.json`/toolchain) for
  portability and CI-ability. This is in scope for dev/00.
- **Language standard**: pin explicitly to **C++23** (`-std:c++23` / `CXX_STANDARD 23`), not a
  floating `stdcpplatest`. Adopt individual stable C++26 features later, opt-in, only once MSVC
  ships them non-preview.
- Target compiler: MSVC (current toolset on this box: 14.51 / VS 2026). Windows-only for now.

## Branch plan (agreed order — revised from original draft after code audit)
1. `dev/00-baseline-tooling` — CMake + vcpkg manifest build (portable, replaces/wraps MSBuild
   project), pin C++23, warnings-as-errors, clang-format + clang-tidy enabled, fix the toolset
   so the project actually builds on current hardware.
2. `dev/01-characterization-tests` — coverage is currently thin (only `GetFileExtension`,
   `DeleteFile`, `CompareFile` are tested; duplicate-detection, rename, and search logic have
   zero coverage). Add tests for existing behavior *before* any structural rewrite, since 02–05
   below will otherwise be flying blind. Include something that can surface the data race noted
   below (thread sanitizer run or stress test).
3. `dev/02-extract-state-and-ui-seam` (rescoped from original "types and ownership") — kill the
   translation-unit-global mutable state (`files`, `copiesForDelete`, `threadsForDuplicates`)
   acting as a hidden singleton; introduce a real owning type (e.g. `FileIndex`/
   `DuplicateFinder`); separate the console UI loop (`StartProgram`) from the engine so the
   interactive paths become testable. Ownership/value-semantics cleanup falls out of this.
4. `dev/03-error-handling` — `std::expected`-based coherent error taxonomy, replacing swallowed
   bool returns and ignored `remove()`/`rename()` results.
5. `dev/04-api-surface` — `span`, `string_view`, concepts, `import std;`, `std::print`.
6. `dev/05-concurrency` — fix the real data race (see Known issues), `jthread`/`stop_token`,
   shared-state audit.

## Build system (as of dev/00)
CMake + Ninja + vcpkg manifest, replacing the old `.sln`/`.vcxproj` (removed). C++23 pinned via
`CMAKE_CXX_STANDARD 23`. `/W4 /WX` (MSVC) warnings-as-errors on our own target. `.clang-format`
and `.clang-tidy` added at repo root.

**`import <header>;` (individual std header units) does not work under CMake/Ninja/MSVC** — the
original project relied on MSBuild's proprietary `BuildStlModules` machinery to prebuild std
header-unit BMIs, which has no portable CMake equivalent short of the still-experimental
`CXX_MODULE_STD`/`import std;` gate (version-fragile — the opt-in gate UUID changes across CMake
releases by design). Fixed by switching `CopyFinderModule.ixx`'s global module fragment to plain
`#include <...>` directives (the standard, portable pattern for wrapping the stdlib in a module
today) and adding the corresponding `#include`s to `Main.cpp`/`Tests.cpp`, which had been relying
on the module transitively re-exporting standard headers via `export import`. Revisit `import
std;` in dev/04-api-surface once CMake's support for it stabilizes without the experimental gate.

**clang-tidy cannot analyze code that imports `CopyFinderModule`** — clang and MSVC use
incompatible, vendor-specific binary module interface (`.ifc`) formats, so clang-based tooling
cannot read a module compiled by `cl.exe`. `Main.cpp`/`Tests.cpp` error out at the `import
CopyFinderModule;` line; `CopyFinderModule.ixx` itself can't be scanned at all because MSVC's
module response-file flags (`/interface`, `/ifcOutput`, `@...modmap`) aren't understood by
clang-cl's driver. This is a known cross-vendor limitation, not a config error — `.clang-tidy` is
in place (not wired as a hard build gate, since most findings duplicate already-tracked future-
branch work below) and will type-check ordinary, non-module-importing code; full coverage isn't
achievable while this project uses an MSVC-compiled named module.

## dev/01-characterization-tests status: done
Added 13 new tests (via temp dirs + captured stdout, since `files`/`copiesForDelete`/
`threadsForDuplicates` aren't exported) covering `ListAllDuplicates`/`DeleteAllCopies`,
`RenameFiles`, `SearchFiles`, `PrintFiles`, and `ListAllFiles`'s caching quirk — the previously
0%-covered core logic. Suite is now 22 tests total; 20 run by default (all green), and 2 are
`DISABLED_` regression tests for real crash bugs confirmed empirically during this branch (see
below) — re-enable them once the corresponding fix branch lands, at which point they become the
proof the fix holds.

Two bugs already listed below turned out to be worse than "known issue" — both are confirmed,
reproducible **crashes**, not just latent UB:
- The `ThreadHelper` data race isn't theoretical: `ListAllDuplicatesTest.
  DISABLED_ConcurrentExtensionScanStressTest` reliably crashes the process (access violation)
  after a handful of iterations when run with the `DISABLED_` prefix removed. No ThreadSanitizer
  needed to prove it — ordinary repetition under a normal Debug build does it.
- `PrintFiles` has no bounds check before indexing `filesElements[0]`/`[1]` — confirmed to crash
  ("vector subscript out of range") whenever fewer than two files are loaded.
  `PrintFilesTest.DISABLED_CrashesWithFewerThanTwoFilesLoaded` reproduces it on demand. This is a
  new finding from this branch, not in the original audit.

## Known issues found during audit
Fixed in dev/00 (mechanical, warnings-as-errors/CTest-forced fixes, no behavior redesign):
- **Inverted test-result check (real bug)**: `Main.cpp`'s `main()` did
  `if (!ResultRunTests())` — since `RUN_ALL_TESTS()` returns 0 on success (gtest convention),
  this printed "Tests failed!" and exited 1 exactly when tests *passed*, and would have silently
  continued into `StartProgram` had a test actually failed. Found while wiring up CTest (all 9
  gtest cases do pass). Fixed by removing the `!`.
- `SearchFiles`: `std::tolower(char)` called on plain (possibly signed) `char` — UB for non-ASCII
  bytes, and flagged as a hard error under `/W4 /WX` (`C4244`). Fixed with
  `static_cast<unsigned char>`/`static_cast<char>` at all four call sites.

Not yet fixed — track through the branches below:
- **Data race (confirmed crash, not just theoretical UB)**: `ThreadHelper` in
  `CopyFinderModule.ixx` spawns one raw `std::thread` per extension; all threads write into the
  same `unordered_map` `copiesOfElems` via `operator[]` with no synchronization. Reliably crashes
  under stress (verified in dev/01 — see `ListAllDuplicatesTest.
  DISABLED_ConcurrentExtensionScanStressTest`). Target: dev/05; re-enable that test once fixed.
- `SearchFiles`: suffix-lowercasing loop iterates over the (empty) destination string instead of
  `suffix` — suffix filtering is dead code today. Deliberately left unfixed in dev/01 (that branch
  was scoped to adding test coverage, not behavior changes); the current broken behavior is
  captured by an *active* test, `SearchFilesTest.SuffixFilterCurrentlyMatchesNothing` — when this
  is fixed, that test must be rewritten to assert the file IS found, not just deleted.
- **`PrintFiles` OOB crash (confirmed, found in dev/01)**: indexes `filesElements[0]`/`[1]` with
  no check that at least two files were loaded; crashes ("vector subscript out of range") with
  fewer than two. Reproduced by `PrintFilesTest.DISABLED_CrashesWithFewerThanTwoFilesLoaded`.
  Natural fit for dev/02 (touches the same global-state cleanup); re-enable that test once fixed.
- `StartProgram`: missing `break` after `case 1:` in two nested switches (falls through to
  `default`); currently harmless by luck.
- `FileInfo::operator<` isn't a real strict weak ordering (two different-size-... same-size,
  different-path files compare as equivalent). Works only because it's solely consumed by a
  `multiset` bucketing by size — would misbehave if reused elsewhere (e.g. `std::sort`).
- `using namespace std::filesystem;` at module scope in `CopyFinderModule.ixx` pollutes
  consumers and risks shadowing `std::remove` from `<algorithm>`.
- Manual path concatenation with hardcoded `"\\"` instead of `std::filesystem::path::operator/`.
- clang-tidy, run manually against `Tests.cpp` up to its `import` line, surfaced real findings
  worth carrying into later branches: `remove()` return value ignored (`cert-err33-c`, matches
  the "no error handling" theme), redundant `std::string expected{""};` init, a few `if` bodies
  without braces.
