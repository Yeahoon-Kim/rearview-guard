# Clean-install test report

Latest: 2026-12-07, commit tested **0dabdff**, all defaults (`RG_SUP=plms`, `RG_SCREEN=auto`, `RG_AI=auto`, `RG_DEPTH=auto`, `RG_VCPUS=2`) with the AI detection, the depth model and QNX Screen installed and **active**. Earlier passes: 2026-12-05 on d739e51 (PLMS default, AI / depth / Screen not installed) and 2026-12-04/05 on 08efc95 (own-supervisor default); summaries below.

## Latest pass (2026-12-07, commit 0dabdff)

### Environment
- Same method as the earlier passes: same WSL2 Ubuntu 26.04 distro (kernel 6.6.87.2, QEMU 10.2.1, Python 3.14.4, KVM), a **new Linux user** `rgtest` (empty home, no ssh key, no `~/qnxvm`, no `~/dl`, no `~/cnnqnx`), fresh `git clone` of the local repository, every step from `docs/install.md` in order. The user, its temporary sudo rule and the read-only mount were removed afterwards (0 qemu processes left).
- QNX SDP 8.0 not reinstalled: the existing SDP was exposed read-only at `/opt/qnx800` (`QNX_SDP=/opt/qnx800`) and the license files copied to `~/.qnx/license`. The SDP contains PLMS and the Screen packages.
- AI files downloaded in the new user's home exactly as documented: `bash scripts/ai_download.sh` (ncnn source, NanoDet-Plus-m model, Depth Anything V2 Small export; no system `cmake`, so the CMake release was downloaded too; sizes and sha256 checked by the script) into `~/dl`, then `bash scripts/build_ncnn.sh` into `~/cnnqnx`.
- The author's VM (idle, no make / test / recording process running) was stopped before the test and restarted with `RG_VCPUS=4 make vm-start` afterwards (its previous state).
- The WSL distro restarted once by itself between two steps (after the 4-vCPU `make test`); that removed the read-only SDP mount, which was re-created before the remaining steps. Not related to the repository.

### Results (fresh clone, fresh VM image, defaults)
| step | result |
|---|---|
| `make setup-host` | PASS (3 s); added the user to `kvm` / `libvirt`, created the ssh key; new login shell per step |
| `make setup-vm` + `make vm-start` | PASS (3 s + 14 s, IP found, 2 vCPUs). First boot printed `vm.sh: repaired .../disk-qemu.vmdk` (documented in Troubleshooting; harmless) |
| `bash scripts/ai_download.sh` | PASS (34 s; `~/dl` 483 MB including the unpacked ncnn source and CMake) |
| `bash scripts/build_ncnn.sh` | **FAIL, then PASS after a fix**: first run stopped at once with `~/cnnqnx/build-qnx-slim.cmake.log: No such file or directory` (the script writes its log into `~/cnnqnx` before anything creates that directory; never seen on the author machine, where `~/cnnqnx` existed). Fixed in `scripts/build_ncnn.sh` (one `mkdir -p` of the output parent directories); with the fix both builds (slim and OpenMP) succeeded in 239 s |
| `make deploy` | PASS (15 s): build including `ai_dist`, `ai_depth`, `screen_view`; `PLMS copied ... (configuration dry run OK)`; `QNX Screen copied`; `AI model copied`; depth model made from `~/dl` (`depth_make_model.py`) and copied to `/dev/shmem` (46 MB) |
| `make test` | PASS, exit 0, 3 of 3 checks (36 s); all `PAR end` lines `cam_parent=plms`; `screen_view_pid` non-zero in the isolated runs (0 in the monolithic run, by design); no `NOTE ... not available` line. Process list on the VM during the run: `supervisor`, `plms`, `cam_drv`, `rear_view`, `screen_view`, `screen`, `vncserv`, `ai_dist`, `ai_depth`, `dist_tx`, `can_vloop`. VM logs: `ai_dist` model loaded (53-68 ms), `ai_depth` model loaded (636 ms) and producing results (`infer+fit` 230-390 ms, fit ok). Repeated once: PASS |
| `scripts/clean_install_test.sh` | PASS (45 s), 3/3, `cam_parent=plms`; PLMS, Screen, AI model and depth model deployed from the `git archive` tree |
| `make demo` | PASS: all 8 steps; http://localhost:7831 HTTP 200; LIVE in steps 2-5, "PLMS restarted cam_drv" in step 5, FAULT in steps 6-7, "no video from rear_view" in step 8. During the demo the VM ran `screen_view`, Screen, `vncserv`, `ai_dist`, `ai_depth`, `dist_tx`, `can_vloop`; `host/rfb_grab.py <VM IP> 5900` returned a 1024x600 PNG of the Screen window ("REARVIEW GUARD / QNX SCREEN") |
| `make bench N=2` | PASS (135 s): isolated 100% in all 7 rows; monolithic 0% for frozen / hang / crash, 100% for no fault and driver faults |
| `make c4 N=2 REPS=1` | PASS (147 s): verdict PASS, warnings 231-252 ms, 0 stale / bad / repeated frames, no false warning |
| `make c8 N=2 REPS=1` | PASS (104 s): C8-1 PASS; PLMS recovery p50 31 / 215 / 216 ms (crash / spin / block), own supervisor 30 / 208 / 228 ms; 100% images |
| `RG_VCPUS=4 make vm-start`, `make deploy`, `make test` | PASS: `vm.sh` built `~/qnxvm/rg_clusters/ifs.bin` and started 4 vCPUs (12 s); `make test` 3/3 (35 s), `PIN ncpu=4 pin=on safe_mask=0x3 ai_mask=0xc`; `ai_depth` threads logged `runmask=0xc` in the 4-vCPU runs (0x3 = all CPUs in the 2-vCPU runs). Run twice (the second after the WSL restart): PASS both |
| `make vm-stop` | PASS (0 qemu processes) |
| `git status` in the clone after all steps | clean (bench / c4 / c8 wrote to the untracked `results/run/`) |

### Newly covered compared with the 2026-12-05 pass
- AI obstacle distance (`ai_dist`, `dist_tx`, `can_vloop`), depth distance (`ai_depth`, model made and copied by `make deploy`) and QNX Screen output (`screen_view`, Screen server, `vncserv`) installed from scratch by following `docs/install.md`, and running during `make test`, `make demo`, bench, C4 and C8 short runs.
- The 4-vCPU start path (`RG_VCPUS=4`, cluster boot image, pinning) on a fresh VM image.

### Still not verified (in addition to the list below)
- `make c9`, `make c9b`, `make c9c`, `make c10`, `make c7` were not run in the clean user; no full-size runs.
- The AI overlay content (`RG_CAM=raw:.../photo.raw make demo`) and an interactive VNC viewer were not checked; only the process list, the VM logs and one PNG grab of the Screen window.
- `RG_AI=on` / `RG_DEPTH=on` / `RG_SCREEN=on` and the `off` settings were not run in the clean user.

### Problems found in this pass
1. `scripts/build_ncnn.sh` failed in an empty home (log written into `~/cnnqnx` before it exists). Fix: `mkdir -p "$(dirname "$NCNN_QNX")" "$(dirname "$NCNN_QNX_OMP")"` after the variables are set. Verified in the clean user.
2. `docs/install.md`, section "Number of virtual CPUs": the default was shown as a leftover placeholder `<<DEFAULT>>`; replaced with **2** (the value in `scripts/env.sh`).

## Pass 2026-12-05 (commit d739e51, PLMS default, AI / depth / Screen not installed)

### Environment ("as clean as this PC allows")
- Same WSL2 Ubuntu 26.04 distro (kernel 6.6.87.2-microsoft-standard-WSL2, QEMU 10.2.1, Python 3.14.4, KVM) but a **new Linux user** (`rgtest`, empty home, no ssh key, no env vars, no caches, no `~/qnxvm`), created for the test and deleted afterwards together with its temporary sudo rule and the read-only mount.
- Fresh `git clone` of the local repository into that home; every step followed from `README.md` / `docs/install.md` literally. No file of the author's working directory was used.
- QNX SDP 8.0: **not reinstalled** (needs a myQNX account/license; not possible here). The existing SDP was exposed **read-only** to the new user at `/opt/qnx800` (`QNX_SDP=/opt/qnx800`, a documented override) and the author's license files were copied to the new user's `~/.qnx/license`. This SDP includes the PLMS packages (`com.qnx.qnx800.target.qplms`, `.qplms.utils`), installed together with the rest of the SDP.
- QNX VM image: created new with `make setup-vm` (mkqnximage) in the new user's home and booted with `make vm-start`; stopped after the test (0 qemu processes). The author's own VM was stopped during the test.
- UDP 7830 / TCP 7831 only.

### Results (commit d739e51, fresh clone and fresh VM image, default `RG_SUP=plms`)
| step | result |
|---|---|
| `make setup-host` | PASS (6 s); no PLMS warning (PLMS found in the SDP). It added the user to `kvm`/`libvirt`; a new login shell was enough here (the test used `su -` for each step) |
| `make setup-vm` + `make vm-start` | PASS (21 s, IP found) |
| `make deploy` | PASS (3 s): binaries copied, `PLMS copied ... (configuration dry run OK)`, `plms -d` rc 0 |
| `make test` | PASS, exit 0, 3 of 3 checks (35 s); all three `PAR end` lines `cam_parent=plms` |
| `scripts/clean_install_test.sh` (git archive, build, deploy, test) | PASS (39 s), 3/3, `cam_parent=plms` |
| `make demo` | PASS: all 8 steps ran, viewer http://localhost:7831 returned HTTP 200, LIVE in steps 2-5, driver faults in step 5 reported as "PLMS restarted cam_drv", FAULT banners in steps 6-7 (latched freeze kept the warning until release), "no video from rear_view" in step 8 |
| `make bench N=2` | PASS: isolated 100% in all 7 rows; monolithic 0% for frozen / hang / crash, 100% for no fault and driver faults |
| `make c4 N=2 REPS=1` | PASS: verdict PASS, warnings 223-266 ms, 0 stale / bad / repeated frames, no false warning |
| `make c8 N=2 REPS=1` | PASS: C8-1 PASS; PLMS recovery p50 55 / 299 / 298 ms (crash / spin / block), own supervisor 43 / 225 / 209 ms |
| `make deploy test RG_SUP=builtin` (opt-in) | PASS: PLMS not copied, 3/3, all `PAR end` lines `cam_parent=supervisor` |
| `make vm-stop` | PASS (0 qemu processes) |

### Checked on the author machine only (not in the clean user, 2026-12-05)
- Error paths when PLMS is missing: `make deploy` with an SDP without PLMS stops with an error naming the SDP packages and `RG_SUP=builtin`; `make test` with PLMS removed from the VM stops at once (`supervisor: QNX PLMS not found ...`, `rg_test: supervisor exited (status 3)`), exit 1, nothing left running.
- Longer short runs with the PLMS default: `make bench N=4`, `make c4 N=3 REPS=1`, `make c8 N=3 REPS=1` all PASS (README "Verification status").

## Not verified (all passes)
- A new QNX SDP installation, myQNX account and license activation, and whether a fresh SDP install includes the PLMS packages by default (ours does; installed together with the SDP). Documented only.
- The PLMS configuration (`scripts/rg_plms.cfg`) against QNX documentation: its syntax was inferred from `plms -d` and the binary because the SDP has no PLMS documentation or example. Only the dry run and the measured behaviour were checked.
- A different OS install (new WSL distro / Ubuntu 22.04 / native Linux). Same distro, same apt packages, same kernel; a second user does not rule out dependence on system-wide state (apt packages already present, libvirt `virbr0`). `make setup-host` therefore did not exercise a real package install or the `wsl --shutdown` group step.
- Full-size runs (`make bench` n=20, `make c4` 30x3, `make c7`, `make c8` 30x3) with the PLMS default: the published bench / C4 / C7 tables were measured with the own-supervisor restart (`RG_SUP=builtin`); only short runs were repeated with PLMS. `make c7` was not run in this test.
- aarch64 build, real hardware, Windows-native or macOS hosts. Clone from a local path, not a remote.

## Earlier pass (2026-12-04/05, commit 08efc95, own-supervisor restart default)
Same procedure: setup-host, setup-vm, vm-start, deploy, test (3/3), `clean_install_test.sh`, demo, `make bench N=2`, `make c4 N=2 REPS=1` all PASS (also `make bench N=4`, `make c4 N=3 REPS=1`). Problems found then and fixed: (1) `make setup-host`'s apt upgrade of QEMU cleared the `qemu-bridge-helper` setuid bit, so the VM got no network (now handled by `setup_host.sh`, fast failure in `vm.sh`); (2) `make bench` / `make c4` overwrote the committed results (now write to untracked `results/run/`); (3) README verification text and time estimates fixed; (4) install notes on groups, `QNX_SDP` readability and git "dubious ownership" added.

## Problems found in the 2026-12-05 pass
None in the clean-user run. Found and fixed during development of the change, before the commit: in a first version a missing PLMS on the VM left `make test` hanging (processes started before the failure kept the ssh session open); the supervisor now checks PLMS before starting anything, and the test harness stops at once when the stack does not come up.
