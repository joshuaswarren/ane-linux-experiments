# ANE workspace memory budget probe — 2026-11-29 (lane w98, row R100)

Question: the largest model payload the ANE workspace holds, per Mac.
Probe: `ane-bo-probe` (omarchy-ane `tools/ane-bo-probe.c` @ `d8d43437`,
unmodified on `origin/main`), which binary-walks `DRM_IOCTL_ANE_BO_INIT` /
`BO_FREE` sizes — kernel allocator + DART mapping only, no firmware command,
no submission. Cross-built static aarch64 (`aarch64-linux-gnu-gcc -O2
-static -Iane/src/uapi/drm`), sha256 of the binary in `binary.sha256`.
Each run held the host's gpu-turn lock `/tmp/m1-gpu.lock` (`flock -n`).

## Result table

| Host (label) | Chip | Driver | DART window | Largest single BO | Ceiling observed | Occupancy note |
|---|---|---|---|---|---|---|
| m1max-host | t6001 / j316c | `ane` | 4 GiB | **4095 MiB ok** | 4096 MiB ENOSPC; >4 GiB EEXIST | no resident service; full window usable minus a few MiB of reserved top pages |
| m1-host | t8103 / j293 | `ane` | 4 GiB | **3548 MiB ok** (best observed) | ~3.0–3.5 GiB varies run to run | resident `mlx-omarchy-ane` service holds the node and a shifting ~0.5–1 GiB working set; single-BO success tracked its free window |
| m2-host | t6021 / j414c | `ane_t6021` | — | *not probed — ssh-guard needs Main's `m2.go`* | driver cap `bo_total_max_mb` = **12288 MiB** | `bo_total_bytes` 2.6 MB idle |
| m5-host | t6050 / k114c | `ane_t6021` | — | *not probed — ssh-guard needs w7C `M5_WORD`* | driver cap `bo_total_max_mb` = **12288 MiB** | `bo_total_bytes` 0 idle |
| m6-host | t8152 / j873 | — | — | **N/A** | no `/dev/accel`, no `ane*` module on boot `7.1.12-aurora-m6usb` | ANE not exposed on the current kernel |
| mac-desktop | M1 Ultra | — | — | **N/A** | macOS; DRM probe not applicable | — |

## Numbers that matter

- Both probed hosts expose a **4 GiB DART window**; the per-BO allocatable
  maximum is the window minus reserved pages (m1max-host: ~1 MiB) or minus
  reserved pages plus a resident tenant (m1-host: ~0.5–1 GiB).
- Single-BO contiguous ≠ total budget. A model can span several BOs:
  `ane_t6021` caps *total* live BO bytes at `bo_total_max_mb` (12 GiB
  configured); the `ane` driver has no total cap — its bound is the 4 GiB
  window.
- On `ane` (t6001/t8103) the practical per-model ceiling is therefore
  ~3.5–4 GiB of mappable payload in one DART window; on t6021/t6050 the
  configured ceiling is 12 GiB, unprobed here.

## Provenance

- Probe source: omarchy-ane `tools/ane-bo-probe.c` @ `d8d43437` (origin/main).
- m1max-host: kernel `7.1.12-2-20261103.2-lab-ARCH`, module `ane`,
  `map_mode=3`, `dart_contain=Y`, 64 GiB RAM, accel0 idle.
- m1-host: kernel `7.3.0-2-20261110.1-lab-ARCH`, module `ane`,
  `map_mode=3`, `dart_contain=Y`, 16 GiB RAM; accel0 held by
  `mlx-omarchy-ane` (pid observed via `fuser`).
- Boundary runs in `probe-m1max.log`, `probe-m1.log`.
- Driver refusal signature in dmesg: `ane 26bc04000.ane: out of ANE
  space: -28` (ENOSPC from the drm_mm allocator).

## Caveats

- The `ane` driver's BO free is deferred; a ladder run that hammers the
  boundary reads low for a few seconds — treat sub-MiB boundary jitter
  (±64 MiB observed) as allocator noise, not a hard wall.
- m1-host's number is "free space under the resident service", not the
  bare-metal ceiling; stopping the service should approach m1max-host's
  4095 MiB.
- m2-host and m5-host runs are queued behind their ssh-guard words; their
  rows carry the driver-configured cap only.
