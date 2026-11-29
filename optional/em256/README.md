# Optional FZ-EM256 build

This is a separate build for testing FZ-EM256 menu and save-management support
without flashing the ODE. The repository's normal sources, build scripts and
standard image are unchanged. Do not replace the default release automatically.

## Compatibility

Adds FZ-EM256 support to the menu and save manager without requiring the ODE to be flashed. I suggest offering this as a secondary, optional build.

This change does not resolve existing game compatibility limitations when the FZ-EM256 is connected. For example, Lucienne’s Quest (also as Sword & Sorcery JPN release) also failed in testing from a burned disc, independently of this menu patch. Further testing found no additional issues, but full compatibility across all games and hardware configurations is not guaranteed. Unplugging the FZ-EM256 before booting up the console solves the problem with these edge cases.

## Behavior

- Adds an FZ-EM256 save manager: copy, verify, usage figures and confirmed deletion.
- Confirmed EM256 absence selects the upstream C5/restart launch sequence.
- A detected EM256 or inconclusive detection retains the tested resident-launcher path.
- No device formatting, hardware power switching or ODE flashing is performed.
- The connected-unit path retains a launcher and patched system modules. This is
  not a promise of the stock game's memory environment.

## Build inputs

1. The same Norcroft tools and 3do-devkit used by the normal build, on PATH.
   Development used ARM C 4.91 and ARM SDT 2.51.
2. Python 3, `unicorn` for native ARM decompression validation, LLVM `clang` and
   `ld.lld` with ARM support.
3. `3dt`; tested revision `7a350932c63ad2c079e353fbbb86148a73ecd828` of
   https://github.com/trapexit/3dt .
4. A user-supplied original thgill boot image, SHA256:
   `426aeda4903d91aa769b1c110199f99ce180285cd2bb44b60a4eba238beba1df`.
5. A user-supplied Panasonic `StorageDriver`, SHA256:
   `3fb7a7b97794178150e84f86d9c35340d647db5a13e741c92f9cddc3fe0fe364`.
   This driver was verified byte-identical to the one on Storage Manager -
   Memory Kanri (Japan). Extract it with 3dt from your own image. The driver,
   original system binaries, SDK and console ROM are not included here.

From the repository root, with a fresh `build/em256` directory:

```sh
DEVKIT=/absolute/path/to/3do-devkit sh optional/em256/build.sh
python3 optional/em256/make_disc.py /path/to/original/boot.iso \
  /path/to/StorageDriver /path/to/output/boot.iso
```

The scripts refuse to overwrite outputs and reject unsupported baseline hashes.
The source overlay is checked against this upstream revision before staging;
future upstream edits require review rather than silently replacing changed code.
The image builder reconstructs the system hooks from assembly, retains the tested
black initialization delay, repacks, verifies, and compares every file against
`tested-payloads.json`. It refuses to publish an output with different payloads.
The assembly names preserve their development identifiers so their provenance is
traceable; obsolete diagnostics remain in these tested hooks. Cleanup is separate
work and must not be disguised as the tested build.

## Validation and limits

See `VALIDATION.md`. Real hardware testing is separate from compilation, signature
checks, mock tests and emulator results. This optional package does not include
experimental game patches, unit-disable attempts or title-specific launch fixes.
