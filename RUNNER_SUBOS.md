# Ninja for Runner SubOS (`rbc64-runner`)

Fork oficial de [ninja-build/ninja](https://github.com/ninja-build/ninja) portado para compilarse y ejecutarse de forma nativa en **Runner SubOS (`rbc64-runner`, LP64 64-bit)** como binario `.ran` firmado (`build/bin/ninja.ran`), sin WebAssembly ni emulación POSIX.

## Cambios en la rama `runner-subos`

- **`src/subprocess-runner.cc`** (nuevo): backend paralelo de `Subprocess` / `SubprocessSet` sobre `std::thread` + `std::mutex` + `std::condition_variable` invocando la syscall nativa `Process.execCaptureMem` de `runner.host.ldl` (captura de hasta 256 KB de stdout+stderr combinado por tarea, soporte real de `-j N` en paralelo y modo `use_console` heredado).
- **`src/subprocess.h`**: campos específicos bajo `#elif defined(__RUNNER_SUBOS__)` (`std::thread worker_`, `ExitStatus`, `std::mutex`, `std::condition_variable`, `completed_pending_`).
- **`src/util.cc`**: stub de `GetLoadAverage()` bajo `defined(__RUNNER_SUBOS__)` retornando `-0.0f` (igual que otras plataformas sin `getloadavg`).

## Cómo compilar `ninja.ran`

Desde la raíz del workspace de `RunnerECO` (con `build/llvm/bin/clang++.exe`, `libc.ldl`, `libc++.ldl` y `runner.host.ldl` ya compilados):

```powershell
python RunnerECO\tools\build_ninja.py
```

### Firma digital (opcional, requerida para `Host::Permissions::SpawnChild`)

```powershell
.\build\bin\runner.exe build\bin\novasigner_signed.ran `
  /cwd/build/bin/ninja.ran -o /cwd/build/bin/ninja.ran `
  --sign /cwd/build/bin/JAN_Software_Distribution.pfx --pass 1234
```

### Ejecución dentro de Runner SubOS

```powershell
.\build\bin\runner.exe build\bin\ninja.ran --version
.\build\bin\runner.exe build\bin\ninja.ran -C /cwd/ruta/al/proyecto -j 4
```
