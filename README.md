# Novomatic recruitment tasks

Three C++20 tasks built with CMake + Conan:

- `task1_ticket_vending` - ticket vending server (TCP) + console client.
- `task2_blueprint_autolayout` - graph auto-layout (layered + force-directed) with SVG + optional wxWidgets GUI.
- `task3_log_analyzer` - indexed log query engine with a small CLI.

## Prerequisites

- CMake 3.20+
- Conan 2.x
- A C++20 compiler. Tested with MinGW-W64 (g++ 13.2) on Windows and GCC/Clang on Linux.

## Build and test

Windows (PowerShell):

```powershell
.\scripts\bootstrap.ps1 -BuildType Release -RunTests
```

Linux / macOS:

```bash
./scripts/bootstrap.sh Release false true
```

Positional args are: build type, enable wxWidgets GUI (`true`/`false`), run tests (`true`/`false`).

Manual Conan + CMake equivalent:

```powershell
conan install . --output-folder=build/conan --build=missing -s build_type=Release -o "&:with_wx=False"
cmake -S . -B build-conan -D"CMAKE_TOOLCHAIN_FILE=build/conan/conan_toolchain.cmake" -DCMAKE_BUILD_TYPE=Release
cmake --build build-conan --config Release
ctest --test-dir build-conan --output-on-failure -C Release
```

## Running the apps

Task 1 needs both a server and a client. Start the server in one terminal, the
client in another:

```powershell
.\build-conan\task1_ticket_vending\ticket_vending_server.exe --port 5050
.\build-conan\task1_ticket_vending\ticket_vending_client.exe --port 5050
```

The protocol is a simple line-based text format (see the comment at the top
of `ticket_vending_server.cpp`), so it can also be poked with telnet.

Task 2 CLI:

```powershell
.\build-conan\task2_blueprint_autolayout\blueprint_autolayout_app.exe `
    task2_blueprint_autolayout\sample_blueprint.json --svg layout.svg
```

Useful flags: `--algorithm layered|force`, `--output result.json`, `--seed N`.

Task 3 CLI:

```powershell
.\build-conan\task3_log_analyzer\log_analyzer_app.exe `
    task3_log_analyzer\sample_logs.txt --source AuthService
```

Both `--from` and `--to` may be used independently for an open-ended range.

## wxWidgets GUI (optional)

Task 2 also ships a small wxWidgets viewer. wxWidgets is not pulled in by
default because it adds a minute or two to the first Conan install:

```powershell
.\scripts\bootstrap.ps1 -BuildType Release -WithWx -RunTests
.\build-conan\task2_blueprint_autolayout\blueprint_autolayout_gui.exe `
    task2_blueprint_autolayout\sample_blueprint.json
```

Without `-WithWx` you still get the CLI, SVG export and all unit tests.

