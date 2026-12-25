# Windows build

This folder holds everything the Windows version adds. All other files are identical to the Linux
version at the commit in `LINUX_COMMIT`, so file names, functions and line numbers match.

Build with Visual Studio 2022 (toolset v143):

```powershell
.\windows\build.ps1 -Test
```

`smoke.sln` has one project per program. Programs and their PDB files go to `windows\out\x64\Release`.
Each project lists all of its own sources, so it also builds on its own:

```powershell
msbuild windows\smoke_server.vcxproj /p:Configuration=Release /p:Platform=x64
```

`posix\` has stand-ins for the POSIX headers that `src\` includes, and `posix.cpp` implements them.
Only `smoke_server` and `smoke_synthetic` use them.

## Keeping both versions the same

Make changes to shared files in the Linux version first, copy them here, and update `LINUX_COMMIT`.
Add new source files to the projects that need them. Then check that nothing else differs:

```
python windows/compare_linux.py <clone of the Linux version>
```
