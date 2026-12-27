# Industrial Robot Safety: A Custom LLVM Pass

![C++](https://img.shields.io/badge/Language-C%2B%2B-00599C?style=flat-square)
![LLVM](https://img.shields.io/badge/LLVM-21.1.8-262D3A?style=flat-square)
![Pass Manager](https://img.shields.io/badge/API-New%20Pass%20Manager-4B8BBE?style=flat-square)
![Platform](https://img.shields.io/badge/Target-x86__64--pc--linux--gnu-FCC624?style=flat-square)

A custom **LLVM New Pass Manager** analysis plugin that inspects LLVM Intermediate Representation (IR) and flags robot movement functions that do not contain a direct call to `emergency_stop_check()`.

> [!CAUTION]
> **Safety Disclaimer:** This project is an academic and compiler-engineering demonstration of static IR analysis. It does **not** verify call ordering, control-flow coverage, reachability, hardware interlocks, or runtime correctness, and it must **not** be used as a substitute for functional safety engineering or certification standards (such as IEC 61508 or ISO 10218) in real industrial robotics systems.

---

## Table of Contents

1. [Abstract](#1-abstract)
2. [Problem Statement](#2-problem-statement)
3. [Objectives](#3-objectives)
4. [Why LLVM and Static Analysis?](#4-why-llvm-and-static-analysis)
5. [Project Architecture](#5-project-architecture)
6. [System Workflow Diagram](#6-system-workflow-diagram)
7. [Technologies and Tools](#7-technologies-and-tools)
8. [Project Directory Structure](#8-project-directory-structure)
9. [Component Overview](#9-component-overview)
10. [Robot C++ Program Explanation](#10-robot-c-program-explanation)
11. [LLVM IR Generation](#11-llvm-ir-generation)
12. [Custom LLVM Pass Architecture](#12-custom-llvm-pass-architecture)
13. [Detailed Explanation of RobotSafetyPass](#13-detailed-explanation-of-robotsafetypass)
14. [New Pass Manager Integration](#14-new-pass-manager-integration)
15. [Build Instructions](#15-build-instructions)
16. [Execution Instructions](#16-execution-instructions)
17. [Verified Static-Analysis Output](#17-verified-static-analysis-output)
18. [Runtime Output](#18-runtime-output)
19. [LLVM IR Observations](#19-llvm-ir-observations)
20. [Safe vs. Unsafe Function Comparison](#20-safe-vs-unsafe-function-comparison)
21. [Limitations](#21-limitations)
22. [Future Enhancements](#22-future-enhancements)
23. [Applications and Significance](#23-applications-and-significance)
24. [Conclusion](#24-conclusion)
25. [Reproducibility Checklist](#25-reproducibility-checklist)

---

## 1. Abstract

Software controlling industrial robots must enforce strict safety invariants before energizing actuators. Relying solely on manual code reviews or runtime testing makes it easy to miss omitted safety calls during maintenance or refactoring. This project presents **RobotSafetyPass**, a lightweight, out-of-tree LLVM New Pass Manager module analysis plugin written in C++ that inspects emitted LLVM IR (`robot.ll`) rather than raw source text.

The pass filters defined functions whose IR symbol name contains `"moveRobot"`, iterates across their basic blocks and instructions, identifies `llvm::CallBase` instructions, and checks whether any direct call targets the unmangled symbol `"emergency_stop_check"`. Using a companion C++ demonstration program (`robot.cpp`), the pass correctly distinguishes between `IndustrialRobot::moveRobotSafely()` (`SAFE`) and `IndustrialRobot::moveRobotUnsafe()` (`WARNING`) without modifying the IR (`PreservedAnalyses::all()`).

---

## 2. Problem Statement

In embedded and industrial robotics firmware, actuator-driving functions (such as motor commands) are frequently invoked from higher-level movement routines. When a developer adds or modifies a movement routine and forgets to invoke an emergency-stop check:

- The program still compiles cleanly with no built-in C++ compiler warnings.
- Unit or integration tests may fail to exercise every movement function or code path.
- Discovering the omission only during hardware testing or operation poses safety and equipment risks.

A compiler-level static check operating directly on LLVM IR provides an automated, repeatable way to flag missing safety-check calls during the build pipeline before a binary is deployed.

---

## 3. Objectives

- Implement a custom LLVM analysis plugin compatible with the **LLVM New Pass Manager** (`PassInfoMixin`, `PassPluginLibraryInfo`, `llvmGetPassPluginInfo`).
- Register a user-invocable pipeline pass named `robot-safety` via `PassBuilder::registerPipelineParsingCallback`.
- Inspect LLVM IR at the module, function, basic-block, and instruction levels using `CallBase`.
- Identify movement routines by matching IR function names containing `"moveRobot"`.
- Detect the presence or absence of a direct call to `emergency_stop_check()` and report clear diagnostics to standard error (`llvm::errs()`).
- Preserve all existing compiler analyses by leaving the IR unmodified (`PreservedAnalyses::all()`).
- Demonstrate the pass end-to-end against a minimal C++ industrial robot simulation containing both safe and unsafe movement functions.

---

## 4. Why LLVM and Static Analysis?

| Aspect | Rationale |
| :--- | :--- |
| **Static Analysis (Compile-Time)** | Inspects code without executing it, catching missing checks before binaries reach target hardware and covering unexecuted functions automatically. |
| **Language-Neutral IR** | LLVM IR abstracts away C++ syntax sugar (templates, inheritance syntax, formatting differences), exposing explicit instructions and resolved call targets. |
| **Structured Call Representation** | All direct and indirect calls appear uniformly as `llvm::CallBase` instructions (`call`, `invoke`, `callbr`), avoiding brittle regex or text matching on `.cpp` files. |
| **Modular Plugin Architecture** | Out-of-tree shared-library plugins (`.so`) load directly into `opt` via `-load-pass-plugin` without recompiling LLVM itself. |
| **Non-Destructive Inspection** | Returning `PreservedAnalyses::all()` ensures the pass integrates cleanly into analysis pipelines without altering generated machine code. |

---

## 5. Project Architecture

The project is separated into two independent pipelines that share the target robotics source file (`robot.cpp`): the **static-analysis pipeline** (via LLVM IR and `opt`) and the **runtime executable pipeline** (via `clang++`).

```mermaid
flowchart TB
    subgraph PluginBuild["1. Pass Plugin Build"]
        PassSrc["RobotSafetyPass.cpp"]
        LLVMConfig["llvm-config flags and libs"]
        PassSO["RobotSafetyPass.so (ELF shared plugin)"]
        PassSrc --> PassSO
        LLVMConfig --> PassSO
    end

    subgraph IRGen["2. IR Generation"]
        RobotSrc["robot.cpp"]
        RobotIR["robot.ll (LLVM IR module)"]
        RobotSrc -->|"clang++ -O0 -fno-inline -S -emit-llvm"| RobotIR
    end

    subgraph Analysis["3. Static Analysis"]
        OptTool["opt (-passes=robot-safety)"]
        Diagnostics["Diagnostics on stderr (SAFE / WARNING)"]
        PassSO -->|"-load-pass-plugin"| OptTool
        RobotIR --> OptTool
        OptTool --> Diagnostics
    end

    subgraph Runtime["4. Runtime Build and Execution"]
        RobotBin["robot executable"]
        Console["Console output on stdout"]
        RobotSrc -->|"clang++ -O0 -fno-inline"| RobotBin
        RobotBin --> Console
    end
```

---

## 6. System Workflow Diagram

The sequence below illustrates the end-to-end compilation, plugin loading, IR inspection, and binary execution workflow.

```mermaid
flowchart LR
    A["robot.cpp"] --> B["Clang Frontend (-O0 -fno-inline -S -emit-llvm)"]
    B --> C["robot.ll"]
    D["RobotSafetyPass.cpp"] --> E["clang++ -fPIC -shared + llvm-config"]
    E --> F["RobotSafetyPass.so"]
    C --> G["opt -load-pass-plugin=./RobotSafetyPass.so -passes=robot-safety -disable-output"]
    F --> G
    G --> H["llvmGetPassPluginInfo() registers 'robot-safety'"]
    H --> I["RobotSafetyPass::run(Module, ModuleAnalysisManager)"]
    I --> J["Report SAFE / WARNING to stderr"]
    A --> K["clang++ -O0 -fno-inline -o robot"]
    K --> L["./robot"]
    L --> M["Simulated Robot Output"]
```

---

## 7. Technologies and Tools

The versions below reflect the verified metadata embedded in the inspected `robot.ll` and `RobotSafetyPass.so` artifacts.

| Component | Technology / Version Observed | Purpose |
| :--- | :--- | :--- |
| **Source Language** | C++ (with `extern "C"` and `__attribute__((noinline))`) | Pass implementation and robot simulation program |
| **Compiler Frontend** | `Ubuntu clang version 21.1.8 (6ubuntu1)` | Emitting LLVM IR, compiling the plugin, and linking `robot` |
| **Host System Compiler** | `GCC: (Ubuntu 15.2.0-16ubuntu1) 15.2.0` (observed in `.so` metadata) | Standard library / toolchain baseline on the original build host |
| **LLVM Runtime Library** | `libLLVM.so.21.1` (linked by `RobotSafetyPass.so`) | LLVM IR APIs, New Pass Manager, and plugin interface |
| **LLVM Optimizer Driver** | `opt` | Loads `RobotSafetyPass.so` and runs `-passes=robot-safety` |
| **Build Flag Helper** | `llvm-config` | Supplies include paths, compiler flags, linker flags, and LLVM libraries |
| **Target Triple** | `x86_64-pc-linux-gnu` | Linux x86-64 ELF target for both `.ll` and `.so` |
| **Documentation Diagrams** | Mermaid | GitHub-native architecture, workflow, and logic diagrams |

---

## 8. Project Directory Structure

### Recommended GitHub Repository Layout

Keep source code, documentation, and `.gitignore` under version control, while excluding compiled binaries and generated artifacts:

```text
industrial-robot-safety-llvm-pass/
├── RobotSafetyPass.cpp   # Custom LLVM New Pass Manager analysis plugin source
├── robot.cpp             # Demonstration industrial robot C++ program
├── README.md             # Project documentation (this file)
├── BUILD.md              # Detailed build flags, troubleshooting, and environment guide
└── .gitignore            # Excludes generated binaries, shared objects, and build artifacts
```

### Status of Inspected Project Artifacts

> [!NOTE]
> When this workspace (`community project`) was inspected on Windows, the directory itself was empty. The analysis in this documentation is based on the exact source code and uploaded artifacts provided:

| File | Role | Status During Inspection | Git Tracking Recommendation |
| :--- | :--- | :--- | :--- |
| `RobotSafetyPass.cpp` | LLVM pass implementation | Provided inline in request | **Commit** |
| `robot.cpp` | Demonstration robot program | Provided inline in request | **Commit** |
| `RobotSafetyPass.so` | Compiled ELF 64-bit shared object (`135,272` bytes, `libLLVM.so.21.1`) | Inspected from uploaded file (not modified) | **Ignore** (build artifact) |
| `robot.ll` | Generated LLVM IR module (`164` lines, Clang 21.1.8) | Inspected from uploaded file (not modified) | **Ignore** by default (or force-add if archiving sample IR) |
| `robot` | Compiled demonstration executable | Not present in workspace or uploads | **Ignore** (build artifact) |
| `RobotSafetyPass` | Extensionless file (checked as possible binary) | Not present in workspace or uploads | **Ignore** if created as a binary |

---

## 9. Component Overview

- **`RobotSafetyPass.cpp`**: Defines the `RobotSafetyPass` class inheriting from `PassInfoMixin<RobotSafetyPass>`, implements the IR inspection logic in `run(Module &M, ModuleAnalysisManager &AM)`, and exports `llvmGetPassPluginInfo()` so `opt` can load it dynamically under the pipeline name `robot-safety`.
- **`robot.cpp`**: Models a simple class hierarchy (`Robot` -> `IndustrialRobot`) with two C-linkage helper routines (`emergency_stop_check()` and `motor_command()`), one safe movement method (`moveRobotSafely()`), and one unsafe movement method (`moveRobotUnsafe()`).
- **`robot.ll`**: Unoptimized (`-O0`) LLVM IR generated from `robot.cpp`. Preserves separate function definitions and explicit calls to `@emergency_stop_check()` and `@motor_command()` because inlining is disabled.
- **`RobotSafetyPass.so`**: Position-independent ELF 64-bit x86-64 shared library compiled from `RobotSafetyPass.cpp` against `libLLVM.so.21.1`.
- **`BUILD.md`**: Companion guide explaining every compiler flag, LLVM version compatibility, troubleshooting steps, and Windows/WSL considerations.
- **`.gitignore`**: Prevents committing `.so` plugins, executables, object files, generated `.ll`/`.bc` IR, build folders, and editor metadata while keeping source files and documentation tracked.

---

## 10. Robot C++ Program Explanation

`robot.cpp` provides a minimal test fixture demonstrating both compliant and non-compliant robot movement routines:

### Free Safety and Actuator Functions

```cpp
extern "C" __attribute__((noinline))
void emergency_stop_check()
{
    cout << "Emergency stop check performed!" << endl;
}

extern "C" __attribute__((noinline))
void motor_command()
{
    cout << "Robot motor activated." << endl;
}
```

- **`extern "C"`**: Disables C++ name mangling so the LLVM IR symbol names are literally `emergency_stop_check` and `motor_command`. This allows `RobotSafetyPass` to perform an exact string comparison against `"emergency_stop_check"`.
- **`__attribute__((noinline))`**: Compiler attribute (Clang/GCC) preventing the optimizer from inlining these functions into callers, ensuring call sites remain visible in LLVM IR. (Note: `-fno-inline` is also passed at compile time.)

### Class Hierarchy

- **Base class `Robot`**:
  - Defines `virtual void robotStatus()`, printing `"Robot is operational."`.
- **Derived class `IndustrialRobot : public Robot`**:
  - Overrides `void robotStatus() override`, printing `"Industrial robot is active."`.
  - **`void moveRobotSafely()`**: Prints `"Safe robot movement."`, calls `emergency_stop_check()`, then calls `motor_command()`.
  - **`void moveRobotUnsafe()`**: Prints `"Robot movement without safety check."`, then calls `motor_command()` **without** calling `emergency_stop_check()`.

### Entry Point (`main`)

Instantiates a stack-allocated `IndustrialRobot robot;`, then invokes:
1. `robot.robotStatus();`
2. `robot.moveRobotSafely();`
3. `robot.moveRobotUnsafe();`

Returns `0`.

*(Minor C++ observation: `Robot` does not declare a virtual destructor. Because `IndustrialRobot` is stack-allocated and never deleted via a base pointer in `main()`, this causes no issue in this program, though a virtual destructor is recommended in production polymorphic hierarchies.)*

---

## 11. LLVM IR Generation

Running Clang with `-O0 -fno-inline -S -emit-llvm` converts `robot.cpp` into human-readable LLVM IR (`robot.ll`):

- `-O0`: Disables optimizations that could restructure or eliminate instructions.
- `-fno-inline`: Prevents function inlining so `call` instructions to `@emergency_stop_check()` and `@motor_command()` stay intact.
- `-S`: Emits textual LLVM assembly (`.ll`) instead of binary bitcode (`.bc`).
- `-emit-llvm`: Targets LLVM IR rather than native x86-64 assembly.

The resulting `robot.ll` file is **164 lines** long and contains type definitions (`%class.Robot`, `%class.IndustrialRobot`, `std::basic_ostream`), vtables/RTTI globals (`@_ZTV15IndustrialRobot`, `@_ZTI15IndustrialRobot`), string constants (`@.str` through `@.str.5`), external declarations for `std::cout` stream operators, and all 9 defined functions.

---

## 12. Custom LLVM Pass Architecture

`RobotSafetyPass` is implemented as a **Module-level analysis pass** using LLVM's New Pass Manager:

| Architectural Property | Implementation |
| :--- | :--- |
| **Base Mixin** | `llvm::PassInfoMixin<RobotSafetyPass>` (CRTP) |
| **IR Granularity** | `llvm::Module` (`ModulePassManager`) |
| **Required Signature** | `PreservedAnalyses run(Module &M, ModuleAnalysisManager &AM)` |
| **IR Mutation** | None (read-only analysis) |
| **Preserved Analyses** | `PreservedAnalyses::all()` |
| **Diagnostic Stream** | `llvm::errs()` (standard error) |
| **Plugin Export** | `extern "C" LLVM_ATTRIBUTE_WEAK PassPluginLibraryInfo llvmGetPassPluginInfo()` |
| **CLI Pipeline Name** | `robot-safety` |

---

## 13. Detailed Explanation of RobotSafetyPass

`RobotSafetyPass::run` traverses the LLVM IR hierarchy (`Module` -> `Function` -> `BasicBlock` -> `Instruction`) using the following logic:

1. **Iterate over functions in module `M`**: `for (Function &F : M)`
2. **Skip external declarations**: `if (F.isDeclaration()) continue;` ignores library prototypes (such as `std::ostream` operators) that have no function body in `robot.ll`.
3. **Filter movement functions by substring match**: `if (!F.getName().contains("moveRobot")) continue;` selects only functions whose IR symbol name contains `"moveRobot"`. In `robot.ll`, this matches the Itanium-mangled names:
   - `_ZN15IndustrialRobot15moveRobotSafelyEv`
   - `_ZN15IndustrialRobot15moveRobotUnsafeEv`
4. **Initialize detection flag**: `bool emergencyStopFound = false;`
5. **Scan all basic blocks and instructions**:
   - Uses `dyn_cast<CallBase>(&I)` to match call instructions (`call`, `invoke`, `callbr`).
   - Resolves the direct callee via `Function *Called = Call->getCalledFunction();`.
   - Checks `if (Called && Called->getName() == "emergency_stop_check")` and sets `emergencyStopFound = true;` if matched. (The loop scans the entire function body rather than breaking early.)
6. **Emit diagnostic output**: Prints the function's IR name followed by either:
   - `SAFE: Emergency stop check found.`
   - `WARNING: Emergency stop check missing!`
7. **Return `PreservedAnalyses::all();`**: Informs the Pass Manager that no IR was modified and all previously computed analyses remain valid.

### Safety Checking Flowchart

```mermaid
flowchart TD
    Start(["Enter RobotSafetyPass::run(M, AM)"]) --> NextFunc{"More functions F in Module M?"}
    NextFunc -- "No" --> ReturnAll(["Return PreservedAnalyses::all()"])
    NextFunc -- "Yes" --> IsDecl{"F.isDeclaration()?"}
    IsDecl -- "Yes" --> NextFunc
    IsDecl -- "No" --> NameMatch{"F.getName().contains('moveRobot')?"}
    NameMatch -- "No" --> NextFunc
    NameMatch -- "Yes" --> InitFlag["emergencyStopFound = false"]
    InitFlag --> ScanIR["For each BasicBlock BB in F, for each Instruction I in BB"]
    ScanIR --> IsCall{"dyn_cast CallBase(&I) succeeds?"}
    IsCall -- "No" --> MoreInst{"More instructions?"}
    IsCall -- "Yes" --> GetCallee["Called = Call->getCalledFunction()"]
    GetCallee --> CheckName{"Called != nullptr and Called->getName() == 'emergency_stop_check'?"}
    CheckName -- "Yes" --> SetTrue["emergencyStopFound = true"]
    CheckName -- "No" --> MoreInst
    SetTrue --> MoreInst
    MoreInst -- "Yes" --> ScanIR
    MoreInst -- "No" --> PrintName["errs(): Function name"]
    PrintName --> FlagCheck{"emergencyStopFound?"}
    FlagCheck -- "Yes" --> PrintSafe["errs(): SAFE: Emergency stop check found."]
    FlagCheck -- "No" --> PrintWarn["errs(): WARNING: Emergency stop check missing!"]
    PrintSafe --> NextFunc
    PrintWarn --> NextFunc
```

---

## 14. New Pass Manager Integration

LLVM's legacy pass manager (`RegisterPass<T>`) has been superseded for optimization pipelines by the **New Pass Manager** plugin API. `RobotSafetyPass.cpp` integrates cleanly with it through `llvmGetPassPluginInfo()`:

```cpp
extern "C" LLVM_ATTRIBUTE_WEAK
PassPluginLibraryInfo llvmGetPassPluginInfo()
{
    return {
        LLVM_PLUGIN_API_VERSION,
        "RobotSafetyPass",
        LLVM_VERSION_STRING,
        [](PassBuilder &PB)
        {
            PB.registerPipelineParsingCallback(
                [](StringRef Name,
                   ModulePassManager &MPM,
                   ArrayRef<PassBuilder::PipelineElement>)
                {
                    if (Name == "robot-safety")
                    {
                        MPM.addPass(RobotSafetyPass());
                        return true;
                    }

                    return false;
                });
        }
    };
}
```

Key integration details:
- **`extern "C"`**: Ensures `opt` can locate `llvmGetPassPluginInfo` via dynamic symbol lookup (`dlsym`).
- **`LLVM_ATTRIBUTE_WEAK`**: Prevents duplicate-symbol linker issues when plugins are linked statically or alongside other passes.
- **`LLVM_PLUGIN_API_VERSION` and `LLVM_VERSION_STRING`**: Embed the ABI version and LLVM version string so `opt` can validate plugin compatibility.
- **`registerPipelineParsingCallback`**: Maps the command-line string `-passes=robot-safety` to `MPM.addPass(RobotSafetyPass())`. Returns `false` for unrecognized pass names so other callbacks can handle them.

---

## 15. Build Instructions

For flag-by-flag explanations and troubleshooting, see [BUILD.md](./BUILD.md).

> [!NOTE]
> **Verification Status (Verified Live):** All four workflow steps were executed and verified in **MSYS2 UCRT64 (Clang/LLVM 23.1.8, `x86_64-w64-windows-gnu`)** on Windows, including running the compiled plugin against both the freshly generated `robot.ll` and the original Ubuntu Clang 21.1.8 `robot.ll`.
>
> **LLVM 23 Header Note:** The original `RobotSafetyPass.cpp` targets **LLVM 21.1.8** and includes `"llvm/Passes/PassPlugin.h"` (which builds unmodified on LLVM ≤ 21). On **LLVM 23.1.8**, that header moved to `"llvm/Plugins/PassPlugin.h"`. To preserve `RobotSafetyPass.cpp` unmodified, live verification on LLVM 23.1.8 compiled a temporary copy with a `__has_include("llvm/Plugins/PassPlugin.h")` guard; see [BUILD.md](./BUILD.md) for details.

### 1. Build the LLVM Pass Plugin

```bash
clang++ $(llvm-config --cxxflags) -fPIC -shared RobotSafetyPass.cpp -o RobotSafetyPass.so $(llvm-config --ldflags --system-libs --libs core passes)
```

### 2. Generate LLVM IR from `robot.cpp`

```bash
clang++ -O0 -fno-inline -S -emit-llvm robot.cpp -o robot.ll
```

### 3. Compile the Demonstration Executable

```bash
clang++ -O0 -fno-inline robot.cpp -o robot
```

---

## 16. Execution Instructions

### Run Static Analysis on LLVM IR

```bash
opt -load-pass-plugin=./RobotSafetyPass.so -passes=robot-safety -disable-output robot.ll
```

- `-load-pass-plugin=./RobotSafetyPass.so`: Dynamically loads the custom plugin.
- `-passes=robot-safety`: Invokes the registered callback and runs `RobotSafetyPass` on the module.
- `-disable-output`: Suppresses emitting transformed bitcode/IR to stdout while allowing diagnostic messages to print to `stderr`.

### Execute the Robot Simulation Program

```bash
./robot
```

---

## 17. Verified Static-Analysis Output

Running `opt -load-pass-plugin=./RobotSafetyPass.so -passes=robot-safety -disable-output robot.ll` on **both** the freshly generated LLVM 23.1.8 `robot.ll` and the original Ubuntu Clang 21.1.8 `robot.ll` produced (exit code `0`):

```text

Function: _ZN15IndustrialRobot15moveRobotSafelyEv
SAFE: Emergency stop check found.

Function: _ZN15IndustrialRobot15moveRobotUnsafeEv
WARNING: Emergency stop check missing!
```

*Note: `RobotSafetyPass` writes warnings to `stderr` via `errs()` and does not modify the IR or force a non-zero exit code from `opt`.*

---

## 18. Runtime Output

Executing the compiled `./robot` binary (`robot.exe` on MSYS2 UCRT64) produced (exit code `0`):

```text
Industrial robot is active.
Safe robot movement.
Emergency stop check performed!
Robot motor activated.
Robot movement without safety check.
Robot motor activated.
```

---

## 19. LLVM IR Observations

Inspection of the uploaded `robot.ll` (`164` lines, emitted by `Ubuntu clang version 21.1.8 (6ubuntu1)`) reveals several notable compiler details:

1. **Unmangled vs. Mangled Symbols**:
   - `emergency_stop_check()` -> `@emergency_stop_check` (line 57) — preserved unmangled due to `extern "C"`.
   - `motor_command()` -> `@motor_command` (line 70) — preserved unmangled due to `extern "C"`.
   - `IndustrialRobot::moveRobotSafely()` -> `@_ZN15IndustrialRobot15moveRobotSafelyEv` (line 109) — Itanium C++ ABI mangling.
   - `IndustrialRobot::moveRobotUnsafe()` -> `@_ZN15IndustrialRobot15moveRobotUnsafeEv` (line 121) — Itanium C++ ABI mangling.
2. **Direct Call Verification Inside Target Functions**:
   - `@_ZN15IndustrialRobot15moveRobotSafelyEv` invokes `call void @emergency_stop_check()` (line 115) followed by `call void @motor_command()` (line 116).
   - `@_ZN15IndustrialRobot15moveRobotUnsafeEv` omits `@emergency_stop_check()` and directly invokes `call void @motor_command()` (line 127).
3. **Declarations Automatically Skipped**:
   - Three external `std::basic_ostream` / `std::endl` declarations appear on lines 63, 65, and 67; `F.isDeclaration()` skips all three.
4. **Inlining Prevented**:
   - Function attribute groups `#0`, `#2`, and `#3` include `noinline optnone`, confirming that helper calls remain explicit `call` instructions in IR.
5. **Devirtualization in `main()`**:
   - Although `robotStatus()` is declared `virtual` in `Robot`, `main()` allocates `IndustrialRobot` directly on the stack (`%2 = alloca %class.IndustrialRobot`), so Clang emits a direct call to `@_ZN15IndustrialRobot11robotStatusEv` (line 82) instead of an indirect vtable dispatch.
6. **Binary Plugin Confirmation**:
   - Header and string inspection of `RobotSafetyPass.so` (`135,272` bytes) confirms it is a 64-bit LSB ELF shared object (`x86-64`) linked against `libLLVM.so.21.1` and containing the symbols/strings `llvmGetPassPluginInfo`, `RobotSafetyPass`, `robot-safety`, `moveRobot`, `emergency_stop_check`, `SAFE: Emergency stop check found.`, and `WARNING: Emergency stop check missing!`.

---

## 20. Safe vs. Unsafe Function Comparison

| Criterion | `IndustrialRobot::moveRobotSafely()` | `IndustrialRobot::moveRobotUnsafe()` |
| :--- | :--- | :--- |
| **LLVM IR Symbol** | `@_ZN15IndustrialRobot15moveRobotSafelyEv` | `@_ZN15IndustrialRobot15moveRobotUnsafeEv` |
| **Matches `"moveRobot"` Filter** | Yes | Yes |
| **Calls `emergency_stop_check()`** | Yes (`robot.ll:115`) | No |
| **Calls `motor_command()`** | Yes (`robot.ll:116`) | Yes (`robot.ll:127`) |
| **Call Order in Source / IR** | Print -> `emergency_stop_check()` -> `motor_command()` | Print -> `motor_command()` |
| **Pass Result** | `SAFE: Emergency stop check found.` | `WARNING: Emergency stop check missing!` |

### Execution Flow Comparison

```mermaid
flowchart TB
    subgraph Safe["moveRobotSafely() — SAFE"]
        direction TB
        S1["Print: 'Safe robot movement.'"] --> S2["Call emergency_stop_check()"]
        S2 --> S3["Call motor_command()"]
    end

    subgraph Unsafe["moveRobotUnsafe() — WARNING"]
        direction TB
        U1["Print: 'Robot movement without safety check.'"] --> U2["Missing emergency_stop_check()"]
        U2 --> U3["Call motor_command()"]
    end
```

---

## 21. Limitations

The current implementation is intentionally minimal. Users should clearly understand what it does **not** check:

1. **No Call Ordering Verification**: It only checks whether a call to `emergency_stop_check` exists anywhere inside the function. Calling `emergency_stop_check()` *after* `motor_command()` would still be reported as `SAFE`.
2. **No Control-Flow Path Analysis**: It scans every basic block linearly without checking dominators or reachability. A call to `emergency_stop_check()` inside an untaken `if` branch or unreachable block would still trigger `SAFE`, even when `motor_command()` executes without a safety check on another path.
3. **No Interprocedural Analysis**: If `emergency_stop_check()` is called inside a helper wrapper function (or in the caller prior to invoking `moveRobot...()`), the pass reports a false-positive `WARNING`.
4. **Direct Calls Only**: `Call->getCalledFunction()` returns `nullptr` for indirect calls (function pointers, callbacks, virtual dispatch). Indirect calls to `emergency_stop_check` are not detected.
5. **Exact Unmangled Name Matching**: Checking `Called->getName() == "emergency_stop_check"` requires `extern "C"` linkage (or an unmangled symbol). A C++ member or overloaded safety function with a mangled name would not match.
6. **Hardcoded Substring Heuristic**: Filtering with `F.getName().contains("moveRobot")` only inspects functions matching that substring. Actuator-driving routines named differently (such as `actuateArm()` or `driveWheel()`) are ignored.
7. **Does Not Check Whether `motor_command()` Is Called**: A function named `moveRobotIdle()` that does not drive any motors is still flagged if it omits `emergency_stop_check()`.
8. **No Dead-Call / Return-Value Check**: The pass ignores whether `emergency_stop_check()` returns a status code or whether the caller branches on a fault condition.
9. **Warning Only (Non-Blocking)**: Reports to `stderr` without failing the build or returning a non-zero exit code.
10. **Optimization Sensitivity**: Without `-fno-inline` / `__attribute__((noinline))`, higher optimization levels (`-O2`, `-O3`) may inline `emergency_stop_check()` into callers and hide the `call` instruction from direct name matching.

---

## 22. Future Enhancements

None of the following features are currently implemented; they represent natural engineering extensions to turn this prototype into a more rigorous static analyzer:

- **Dominator-Tree & Ordering Check**: Use LLVM's `DominatorTree` analysis to verify that `emergency_stop_check()` *strictly dominates* every `motor_command()` call site across all control-flow paths.
- **Actuator-Driven Target Discovery**: Identify functions to analyze based on whether they call actuator sinks (e.g., `motor_command()`), rather than relying on the `"moveRobot"` naming convention.
- **Interprocedural Call-Graph Analysis**: Traverse the `CallGraph` to follow safety checks through wrapper functions and caller hierarchies.
- **Demangled Name Matching**: Use `llvm::demangle()` or annotation attributes (`__attribute__((annotate(...)))`) to remove the `extern "C"` requirement.
- **Return-Value / Guard Validation**: Verify that a boolean/enum status returned by `emergency_stop_check()` is actually checked before calling `motor_command()`.
- **CI/CD Integration & Exit Status**: Add an optional strict mode (or custom diagnostic via `DiagnosticInfo` / exit status) to fail builds in automated pipelines when unsafe functions are found.
- **CMake Build System & Unit Tests**: Add a `CMakeLists.txt` and LLVM `lit` / `FileCheck` regression suite covering safe, unsafe, reversed-order, and conditional-branch test cases.
- **Indirect-Call Awareness**: Emit explicit informational warnings when a movement function contains unresolved indirect calls.

---

## 23. Applications and Significance

- **Industrial Robotics & Motion Control**: Demonstrates how domain-specific safety policies can be encoded directly into compiler pipelines for robot arm, AGV/AMR, and actuator firmware.
- **Automotive & Embedded Systems**: Illustrates static-analysis patterns analogous to custom checks used alongside MISRA C++ or AUTOSAR coding guidelines.
- **Aerospace & Medical Firmware**: Shows how non-intrusive IR passes can supplement peer reviews by automating invariant checks across large C/C++ codebases.
- **Compiler Engineering Education**: Serves as a concise, self-contained example of LLVM's New Pass Manager plugin API, `CallBase` inspection, and C++ name mangling vs. `extern "C"` linkage.

---

## 24. Conclusion

**Industrial Robot Safety: A Custom LLVM Pass** demonstrates how a focused, ~85-line LLVM New Pass Manager plugin can automate a domain-specific safety check directly on compiler Intermediate Representation. By analyzing `robot.ll` non-destructively, `RobotSafetyPass` accurately distinguishes `IndustrialRobot::moveRobotSafely()` (`SAFE`) from `IndustrialRobot::moveRobotUnsafe()` (`WARNING`). While intentionally scoped to direct call-presence detection, it establishes a clear architectural foundation for more advanced dominance-based, interprocedural, and CI-enforced static safety verification.

---

## 25. Reproducibility Checklist

- [ ] Linux (or WSL2 Ubuntu) environment available with `clang++`, `llvm-config`, and `opt` installed.
- [ ] `llvm-config --version` reports the LLVM version installed (original artifacts used LLVM **21.1.8**).
- [ ] `RobotSafetyPass.cpp` and `robot.cpp` are present in the repository root.
- [ ] `RobotSafetyPass.so` builds cleanly with no linker or ABI errors.
- [ ] `robot.ll` generates cleanly using `-O0 -fno-inline -S -emit-llvm`.
- [ ] `opt -load-pass-plugin=./RobotSafetyPass.so -passes=robot-safety -disable-output robot.ll` prints `SAFE` for `_ZN15IndustrialRobot15moveRobotSafelyEv` and `WARNING` for `_ZN15IndustrialRobot15moveRobotUnsafeEv`.
- [ ] `robot` compiles cleanly and prints the expected 6 lines of runtime output when executing `./robot`.
- [ ] Generated artifacts (`RobotSafetyPass.so`, `robot.ll`, `robot`) remain excluded by `.gitignore` before committing to GitHub.
