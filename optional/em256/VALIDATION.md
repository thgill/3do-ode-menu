# Validation record

## Tested hardware and image

Japanese Panasonic FZ-1 with CrownArcade USB ODE and Panasonic FZ-EM256.
Conditional candidate SHA256:
`eb5fdd8fe3e28540ab644c3e4eeb61eb555898638216619d5fa5bf1945473a5f`.

The contributor reported no issues after testing this candidate and further
testing. This does not establish exhaustive coverage of every title, revision,
region, ODE, console or multi-disc transition. Do not turn the proposed test
matrix into a list of completed tests.

Earlier hardware results established save copying and verification in both
directions, loading transferred saves in a game, internal and external deletion,
and the general Dragon Lore launch fix with the EM256 connected/disconnected.
Disc-button IGR worked in those tests.

## Independent compatibility observation

The contributor reports Lucienne's Quest and its Japanese release, Sword &
Sorcery, fail with the EM256 connected. A burned-disc test also failed independently
of this patched menu. This is evidence for a pre-existing compatibility limitation
on that setup; it is not a determination of the game's exact failure mechanism or
proof that every future game failure is independent of this patch.

## Automated checks

- Seven native mock cases cover cached enumeration: absent, present, other device,
  I/O error, short status, request-creation failure and invalid unit count.
- Original candidate: standard RSA and exact Japanese BIOS RSA checks passed.
- Packed image verification and unpacked file comparison passed.
- Local no-EM emulator selected the original C5/reset path. The model did not
  complete this handoff, also seen in its original-menu control. It is not a
  successful gameplay test and does not emulate connected EM256 hardware.
- Source rebuild results are recorded separately during PR preparation.

## Remaining boundaries

The original no-EM launch sequence is restored, not an identical stock boot image.
The connected-unit path retains its small parent launcher and system hooks.
Public claims should describe tested behavior and known limitations explicitly.

## Clean rebuild — 2026-11-30

Both executables were rebuilt from all source files, with no reused object files.
The kernel extensions were reassembled and validated by native ARM decompression.
The resulting ISO is byte-identical to the tested conditional candidate:
`eb5fdd8fe3e28540ab644c3e4eeb61eb555898638216619d5fa5bf1945473a5f`.
Every unpacked payload matches the checked-in hash manifest. The default build's
tracked sources and scripts were left unchanged.
