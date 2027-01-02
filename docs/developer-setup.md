# Build Tonatiuh++ from source

Tonatiuh++ v0.2.0.0 uses C++20, CMake 3.28 or newer, Qt 6, Eigen and, for the graphical application, Google Filament. Coin3D, SoQt, simage and Boost are not required. There is no project-local third-party source build or dependency bootstrap manifest. Obtain Qt and Eigen through the normal SDK/package-manager installation; the Filament bridge is built separately against the official verified Filament SDK.

## Supported release configurations

| Platform | Architecture | Toolchain |
|---|---|---|
| Windows | x64 | MSVC, Windows SDK, Qt 6.10.1 MSVC x64 |
| Ubuntu 26.04 LTS | x64 | C++20 compiler for the application; Clang/libc++ 21 for the official Filament SDK; Qt 6.10.1 |
| macOS 26 | arm64 | Xcode command-line tools, Qt 6.10.1 |

Use Eigen 3-compatible headers (CI downloads Eigen 5.0.0 on Windows; system Eigen packages on Linux/macOS). The official Filament v1.82.0 SDK is selected and digest-verified by `experiments/filament/prepare_ci_sdk.py`. Do not mix runtime material packages from a different SDK or a different Qt kit. The GUI does not require the SDK at runtime. Previous Ubuntu releases and other architectures are not validated release configurations.

Use Python 3.12 or newer for the build helpers, Ninja, Git and GitHub CLI (`gh`, authenticated for SDK download). From the repository root in an activated Python virtual environment:

```sh
python -m pip install -r requirements-build.txt
```

Doxygen is not required. Runtime help uses Sphinx separately. On Windows open an x64 Developer PowerShell for Visual Studio so the MSVC compiler, linker and SDK headers are on the process environment. On macOS install Xcode command-line tools and `brew install eigen ninja`. On Ubuntu 26.04 install the numerical and graphics build prerequisites used by the release workflow:

```sh
sudo apt-get update
sudo apt-get install libeigen3-dev ninja-build clang-21 libc++-21-dev libc++abi-21-dev libgl-dev libglx-dev libegl-dev libx11-dev libxcb1-dev libx11-xcb-dev libxkbcommon-dev libxkbcommon-x11-0 libxcb-cursor0 pkg-config
```

The workflows in `.github/workflows/ci.yml` and `.github/workflows/release.yml` remain the authoritative platform-specific dependency and packaging recipes. No legacy dependency build is required.

## Graphical application and CLI

Use the single source-build helper, which delegates to the existing SDK verification and release-runtime preparation tools, then builds and tests the project with CMake. Set `QT_ROOT_DIR` to your installed Qt prefix or pass `--qt`. Supply `--eigen` only if Eigen cannot be found by CMake. For example, on Windows:

```powershell
python scripts/build_from_source.py --qt C:/Qt/6.10.1/msvc2022_64 --eigen C:/eigen-3.4.1
```

On Linux/macOS, substitute the actual Qt installation prefix (the official Qt SDK layout):

```sh
python scripts/build_from_source.py --qt "$QT_ROOT_DIR"
```

The helper builds the pinned SDK bridge and matching materials under `build-native-filament/` (or the sibling of a custom `--build-dir`), collecting reviewed redistribution notices with the existing packaging helper. It does not compile Filament itself. To avoid a new download or build, supply an already verified SDK via `--filament-sdk`, or reuse a complete runtime prepared with that same Qt kit via `--filament-runtime` and `--filament-notices`. For subsequent rebuilds using the default paths:

```sh
python scripts/build_from_source.py --qt "$QT_ROOT_DIR" --filament-runtime build-native-filament/runtime --filament-notices build-native-filament/notices
```

Use PowerShell's `$env:QT_ROOT_DIR` rather than the shell expansion above on Windows. Set a different build directory with `--build-dir` (use a fresh directory when switching generators, compilers or SDKs). For release packaging add `--no-tests` to exclude test targets. For raw CMake equivalent commands, configure `source` with `-DCMAKE_PREFIX_PATH=<Qt prefix>`, `-DTONATIUHPP_FILAMENT_RUNTIME_DIR=<prepared runtime>`, `-DTONATIUHPP_FILAMENT_NOTICES_DIR=<reviewed notices>` and the desired generator, then build and test in Release.

## Scientific/headless-only build

The same library and CLI can be built without Filament or Qt Widgets:

```sh
python scripts/build_from_source.py --qt "$QT_ROOT_DIR" --headless --build-dir build-headless
```

The corresponding CMake options are `-DTONATIUHPP_NATIVE_CLI_ONLY=ON -DTONATIUHPP_NATIVE_GUI=OFF`. Qt Core/Gui/Qml and Eigen remain required.

## Validation and installation

The Windows Release executables and library are under `build-native/bin/Release/`. Put Qt's bin directory on PATH for direct build-tree execution (CTest supplies its runtime environment).

```powershell
ctest --test-dir build-native -C Release --parallel 4 --output-on-failure --no-tests=error
python tests/scientific/verify_reference_v2.py
& .\build-native\bin\Release\tonatiuhpp-cli.exe --help
& .\build-native\bin\Release\tonatiuhpp-gui.exe
```

Run `python scripts/build_runtime_help.py` before installation. Use a disposable staging directory with `cmake --install build-native --config Release --prefix <staging-directory>`. Follow [installer preparation](../installer/README.md) to deploy Qt, Filament and platform-specific runtime components for distribution. A CTest pass does not replace installed-runtime or interactive GUI acceptance.

If upgrading a development checkout from the Coin-based release, archive the obsolete local `third_party/` directory and generated `cmake/LocalDepsHints.cmake` outside the repository; they are no longer used. Do not copy their libraries to the new installation or reuse old Coin-era CMake caches.

See [scientific validation](scientific-validation.md) and [release policy](release-cycle-checklist.md). Do not regenerate the immutable scientific reference to make a test pass.
