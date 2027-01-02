# Qt Installer Framework skeleton

## Native Filament release payload (v0.2.0.0 candidate)

When the native application is configured with
`TONATIUHPP_FILAMENT_RUNTIME_DIR`, CMake packages only the separate bridge
and five SDK-matched material packages, plus reviewed redistribution notices
from `TONATIUHPP_FILAMENT_NOTICES_DIR`. The release workflow stages this runtime on Windows x64, Ubuntu 26.04 x64 and macOS arm64 using the pinned
official Filament v1.82.0 archives verified by the existing SDK script.
`prepare_filament_runtime.py` builds the bridge and matching materials with
the release Qt kit, runs the existing bridge module contract test, and
collects upstream notices from one pinned source archive without extracting
the source tree or compiling Filament. An interrupted packaging run can reuse
its existing bridge build with `--reuse-build` and a new notices directory.
On Linux it also collects the resolved Clang C++ runtime and distribution
copyright files; CMake installs these in the private lib directory. The
release packaging steps reject a missing bridge, material or notice. The installed native GUI uses Filament without an SDK
path in the environment. The existing IFW staging copies the install tree;
macOS deployment includes the bridge in its runtime audit and Linux checks
its dynamic dependencies. The approved Linux build and release baseline is
Ubuntu 26.04 LTS; older Linux distributions are no longer guaranteed for the
new release. The final versioned three-platform rehearsal passed at `d38282bc`; publication remains pending. The native release is Filament-only; Coin3D and SoQt are no longer
production targets or required package runtimes. The release workflow permits
nonpublishing manual rehearsal without publication. Actual publication requires a separately approved real version tag identifying current master, matching the source version and having release notes. See [source build instructions](../docs/developer-setup.md).


This directory contains the minimal Qt Installer Framework (Qt IFW) foundation for Tonatiuh++.

Files:
- `create_ifw_repository.py` - script to generate a Qt IFW online repository from package data
- `config/config.xml` — installer metadata and default install paths
- `packages/com.tonatiuhpp.app/meta/package.xml` — package metadata for the application
- `packages/com.tonatiuhpp.app/data/` — placeholder package payload directory
- `prepare_ifw_payload.py` — script to stage CMake install output into package data and deploy Qt runtime
- `create_installer.py` — script to generate Qt IFW installer from staged payload

Notes:
- No installer payload is populated yet.
- Installers are configured with platform-specific update repositories.
- The official update-capable installers are generated with Qt IFW and include MaintenanceTool.
- The IFW `Version` fields are rendered from `project(TonatiuhPP VERSION ...)` in `source/CMakeLists.txt` when `create_installer.py` runs.
- The IFW update repository URL is rendered by `create_installer.py`; the default base URL is `https://cst-modelling-tools.github.io/tonatiuhpp`.
- `ReleaseDate` is rendered into package metadata at installer/repository generation time because Qt IFW requires a concrete date value.
- `installscript.qs` registers Windows `.tnhpp` and `.tnhpps` file types with Tonatiuh++ ProgIDs and the installed application icon.

## Prerequisites

- Qt Installer Framework installed and `binarycreator` in PATH or specified via `--binarycreator`
- Qt Installer Framework `repogen` in PATH or specified via `--repogen` when generating update repositories
- Qt deployment tools available on PATH for runtime staging:
  - Windows: `windeployqt`
  - macOS: `macdeployqt` (supported only for `.app` bundle builds)
- CMake build tree configured (e.g., `cmake -S source -B build`)
- Python 3 for running the scripts

## Staging the package payload

Build the runtime help HTML before staging. The GUI opens
`help/html/index.html`, and that directory is generated from `help/Sphinx`:

```bash
python scripts/build_runtime_help.py
```

Run the helper script to stage CMake install output into the Qt IFW package data tree and deploy Qt runtime dependencies.

Example:

```bash
python installer/prepare_ifw_payload.py --build-dir build --config Release
```

This will:
- build the project from `build/`
- install into `build/install-staging/`
- apply Qt runtime deployment on Windows and macOS when supported
- copy the staged tree into `installer/packages/com.tonatiuhpp.app/data/`

The script only allows the package data target under the intended Qt IFW package path, to avoid accidental staging elsewhere.

On Linux, the staging step validates that both direct executables, `bin/qt.conf`, bundled
Qt runtime libraries under `lib/`, and bundled Qt plugin directories under `bin/`
come from the same Qt build used for Tonatiuh++. Packaging fails if the staged
payload points at system Qt plugins or mixes Qt runtime/plugin versions.

The staged payload is then ready for later Qt IFW packaging.

## Generating the installer locally

After staging the payload, run the installer generation script.

Examples:

### Windows
```bash
python installer/create_installer.py --binarycreator "C:\Qt\Tools\QtInstallerFramework\4.6\bin\binarycreator.exe"
```

### macOS
```bash
python installer/create_installer.py --binarycreator "/opt/Qt/Tools/QtInstallerFramework/4.6/bin/binarycreator"
```

### Linux
```bash
python installer/create_installer.py --binarycreator "/opt/Qt/Tools/QtInstallerFramework/4.6/bin/binarycreator"
```

This will:
- validate that the Qt IFW skeleton and staged payload exist
- invoke `binarycreator` to generate the installer
- create a bundled installer that includes the application payload
- embed the platform-specific IFW update repository URL in the installer configuration so MaintenanceTool can use online repositories for later updates
- place the output in `installer/output/` with a platform-specific name

## Generating an IFW online repository locally

After staging the payload, run the repository generation script.

Example:

```bash
python installer/create_ifw_repository.py --repogen repogen --repository-dir installer/repositories/windows --platform windows
```

This will:
- render the package metadata version from `source/CMakeLists.txt`
- run `repogen`
- create an online repository containing `Updates.xml` and package data

Release CI publishes platform repositories under:
- `https://cst-modelling-tools.github.io/tonatiuhpp/windows`
- `https://cst-modelling-tools.github.io/tonatiuhpp/linux`
- `https://cst-modelling-tools.github.io/tonatiuhpp/macos`

## What is intentionally not yet handled

- dependency bundling beyond Qt runtime deployment
- signing or notarization
- OS-specific installer polish beyond binarycreator defaults

## GitHub Actions usage

The Windows release workflow in `.github/workflows/release.yml` reuses the local validated packaging path directly:
- configure and build Tonatiuh++ with the Visual Studio generator
- run `prepare_ifw_payload.py` with an explicit `windeployqt` path
- run `create_ifw_repository.py` with an explicit `repogen` path
- run `create_installer.py` with an explicit `binarycreator` path

Linux and macOS release jobs generate IFW online repositories and IFW installer assets from their staged release payloads. Archive assets may remain available as manual convenience packages, but the official update-capable installation path is the platform IFW installer.
