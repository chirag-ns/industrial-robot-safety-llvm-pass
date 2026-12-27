# Build and Execution Guide

Detailed build instructions, compiler-flag reference, and troubleshooting notes for **Industrial Robot Safety: A Custom LLVM Pass**.

> [!NOTE]
> **Verification Status (Verified Live):** All steps were executed and verified end-to-end in **MSYS2 UCRT64 (`clang++` / `llvm-config` / `opt` 23.1.8, `x86_64-w64-windows-gnu`)** on Windows, against both the newly emitted `robot.ll` and the original Ubuntu Clang 21.1.8 `robot.ll`.
>
> **LLVM 21 vs. LLVM 23 Header Location:** `RobotSafetyPass.cpp` intentionally keeps `#include "llvm/Passes/PassPlugin.h"` to match its original Ubuntu LLVM 21.1.8 target. In **LLVM 23**, that header moved to `llvm/Plugins/PassPlugin.h`. When building on LLVM 23+, replace the include with:
> ```cpp
> #if __has_include("llvm/Plugins/PassPlugin.h")
> #include "llvm/Plugins/PassPlugin.h"
> #else
> #include "llvm/Passes/PassPlugin.h"
> #endif
> ```

---

## 1. Prerequisites

The original artifacts were produced on **Ubuntu Linux (x86-64)** with:

- `Ubuntu clang version 21.1.8 (6ubuntu1)`
- `libLLVM.so.21.1` (LLVM 21.1.x development headers and libraries)
- `opt` and `llvm-config` matching the installed Clang/LLVM version
- `GCC 15.2.0` toolchain / C++ standard library runtime

### Check Installed Versions

```bash
clang++ --version
llvm-config --version
opt --version
```

> [!WARNING]
> **Keep LLVM Versions Aligned:** `RobotSafetyPass.so` links directly against `libLLVM.so.<major>.<minor>` and embeds `LLVM_PLUGIN_API_VERSION`. Always run `opt` from the **same** LLVM installation used to build `RobotSafetyPass.so`.

### Installing on Ubuntu / Debian

If LLVM/Clang is not yet installed (adjust the version number to match your distribution repositories):

```bash
sudo apt update
sudo apt install clang llvm llvm-dev
```

If your distribution installs versioned binaries (for example `clang++-21`, `llvm-config-21`, `opt-21`), substitute those names in the commands below.

### Windows Users

`RobotSafetyPass.cpp` and `robot.cpp` are targeting Linux x86-64 toolchains (`__attribute__((noinline))` and POSIX `.so` shared plugin conventions). On Windows, the most straightforward way to reproduce the exact workflow is via **WSL2 (Ubuntu)** with `clang`, `llvm`, and `llvm-dev` installed.

---

## 2. Step-by-Step Build and Run

Run all commands from the repository root containing `RobotSafetyPass.cpp` and `robot.cpp`.

### Step 1: Build the Custom LLVM Pass Plugin

```bash
clang++ $(llvm-config --cxxflags) -fPIC -shared RobotSafetyPass.cpp -o RobotSafetyPass.so $(llvm-config --ldflags --system-libs --libs core passes)
```

| Flag / Argument | Purpose |
| :--- | :--- |
| `$(llvm-config --cxxflags)` | Adds LLVM header include paths, required preprocessor definitions, and C++ standard/RTTI/exception flags matching how LLVM itself was built. |
| `-fPIC` | Generates Position-Independent Code, required for ELF shared libraries (`.so`). |
| `-shared` | Produces a dynamically loadable shared object rather than an executable. |
| `RobotSafetyPass.cpp` | Pass plugin source file. |
| `-o RobotSafetyPass.so` | Output plugin filename. |
| `$(llvm-config --ldflags --system-libs --libs core passes)` | Adds LLVM library search paths, system dependencies, and the `core` (IR) and `passes` (New Pass Manager) libraries. |

### Step 2: Generate LLVM IR

```bash
clang++ -O0 -fno-inline -S -emit-llvm robot.cpp -o robot.ll
```

| Flag / Argument | Purpose |
| :--- | :--- |
| `-O0` | Disables optimization passes so generated IR closely mirrors source structure. |
| `-fno-inline` | Prevents Clang from inlining helper calls (reinforces `__attribute__((noinline))`). |
| `-S` | Outputs human-readable textual assembly instead of binary output. |
| `-emit-llvm` | Emits LLVM Intermediate Representation (`.ll`) instead of native assembly. |
| `-o robot.ll` | Output IR file path. |

### Step 3: Run the Static Analysis Pass

```bash
opt -load-pass-plugin=./RobotSafetyPass.so -passes=robot-safety -disable-output robot.ll
```

| Flag / Argument | Purpose |
| :--- | :--- |
| `-load-pass-plugin=./RobotSafetyPass.so` | Loads the New Pass Manager plugin dynamically via `llvmGetPassPluginInfo()`. |
| `-passes=robot-safety` | Triggers the pipeline parsing callback registered for `"robot-safety"`. |
| `-disable-output` | Discards IR output stream (since this pass only reads IR); diagnostics still appear on `stderr`. |
| `robot.ll` | Input LLVM IR module to analyze. |

Expected output on `stderr`:

```text

Function: _ZN15IndustrialRobot15moveRobotSafelyEv
SAFE: Emergency stop check found.

Function: _ZN15IndustrialRobot15moveRobotUnsafeEv
WARNING: Emergency stop check missing!
```

### Step 4: Compile and Run the Robot Program

```bash
clang++ -O0 -fno-inline robot.cpp -o robot
./robot
```

Expected output on `stdout`:

```text
Industrial robot is active.
Safe robot movement.
Emergency stop check performed!
Robot motor activated.
Robot movement without safety check.
Robot motor activated.
```

---

## 3. Troubleshooting

| Symptom | Likely Cause | Fix |
| :--- | :--- | :--- |
| `fatal error: 'llvm/Passes/PassPlugin.h' file not found` | Building on LLVM 23+ where `PassPlugin.h` moved | Use `#if __has_include("llvm/Plugins/PassPlugin.h")` guard or include `llvm/Plugins/PassPlugin.h` (see note at top of this file). |
| `llvm-config: command not found` | LLVM development package missing or version-suffixed | Install `llvm-dev` or use the versioned binary (e.g., `llvm-config-21`). |
| `Could not load library './RobotSafetyPass.so'` | Wrong path, architecture mismatch, or missing `libLLVM.so.21.1` | Rebuild `RobotSafetyPass.so` on the current host and pass the exact path (`./RobotSafetyPass.so`). |
| `unknown pass name 'robot-safety'` | Plugin failed to register or wrong `opt` version | Verify `opt --version` matches `llvm-config --version` and ensure `-load-pass-plugin` is supplied. |
| `undefined reference` or RTTI mismatch when linking plugin | Compiler flags mismatched with LLVM build | Always include `$(llvm-config --cxxflags)` (which passes `-fno-rtti` if LLVM was built without RTTI). |
| No output printed by `opt` | IR has no defined functions containing `"moveRobot"` | Confirm `robot.ll` was generated from `robot.cpp` with `-O0 -fno-inline`. |
| `SAFE` changes to `WARNING` after removing `extern "C"` | C++ name mangling changed `@emergency_stop_check` | Keep `extern "C"` on `emergency_stop_check()` when using the exact-name matcher. |
| `opt` returns exit code `0` even with warnings | Expected behavior of current pass | `RobotSafetyPass` writes diagnostics to `stderr` via `errs()` and does not return a failure status. |
| Prebuilt `RobotSafetyPass.so` fails on a different Linux distro | Linked specifically against `libLLVM.so.21.1` | Do not reuse prebuilt `.so` binaries across environments; recompile from `RobotSafetyPass.cpp`. |

---

## 4. Clean Build Outputs

To remove generated files locally (matching `.gitignore`):

```bash
rm -f RobotSafetyPass.so robot.ll robot
```
