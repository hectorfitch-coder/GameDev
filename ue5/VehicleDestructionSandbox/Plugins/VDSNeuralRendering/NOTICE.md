# Notices

## DLSS5ForUE5 (ported code)

- Source: https://github.com/hanmilu/DLSS5ForUE5, branch `ue5.9`, commit `ca42a4eb6d296e435c57728dc693e9acc3267d49` (v0.6.1).
- Copyright (c) 2026 Praveen Kumar. MIT licence, in `LICENSE` beside this file.

Ported and modified: `DLSS5NRViewExtension.*`, `DLSS5NRMotionVectorPass.*`, `DLSS5NRCVars.*`, and the shaders
`DLSS5NRDepth.usf`, `DLSS5NRMotionVectors.usf`, `DLSS5NRMotionCommon.ush`, `DLSS5NRHighlightPreserve.usf`.

Changes: the plugin and module are renamed; the editor module, the start-up DLL load, DLL staging, the caller
filename check, all direct calls into the NR DLL, the recovery, diagnostics, settings and Blueprint classes are
removed; evaluation is left unimplemented behind a run-time gate (`VDSNRGate.cpp`, new code).

## NVIDIA

No NVIDIA file is part of this plugin. It builds against the NGX SDK in NVIDIA's DLSS plugin, which is licensed
separately by NVIDIA. NVIDIA, DLSS and NGX are NVIDIA's trademarks. This is not an NVIDIA product or endorsed by NVIDIA.
