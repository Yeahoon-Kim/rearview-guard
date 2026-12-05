# Clean-install test report

Latest: 2026-12-05, commit tested **d739e51** (PLMS restart of the camera driver is the default). Earlier pass: 2026-12-04/05 on 08efc95 (own-supervisor restart was the default then; summary at the end).

## Environment ("as clean as this PC allows")
- Same WSL2 Ubuntu 26.04 distro (kernel 6.6.87.2-microsoft-standard-WSL2, QEMU 10.2.1, Python 3.14.4, KVM) but a **new Linux user** (`rgtest`, empty home, no ssh key, no env vars, no caches, no `~/qnxvm`), created for the test and deleted afterwards together with its temporary sudo rule and the read-only mount.
- Fresh `git clone` of the local repository into that home; every step followed from `README.md` / `docs/install.md` literally. No file of the author's working directory was used.
- QNX SDP 8.0: **not reinstalled** (needs a myQNX account/license; not possible here). The existing SDP was exposed **read-only** to the new user at `/opt/qnx800` (`QNX_SDP=/opt/qnx800`, a documented override) and the author's license files were copied to the new user's `~/.qnx/license`. This SDP includes the PLMS packages (`com.qnx.qnx800.target.qplms`, `.qplms.utils`), installed together with the rest of the SDP.
- QNX VM image: created new with `make setup-vm` (mkqnximage) in the new user's home and booted with `make vm-start`; stopped after the test (0 qemu processes). The author's own VM was stopped during the test.
- UDP 7830 / TCP 7831 only.

## Results (commit d739e51, fresh clone and fresh VM image, default `RG_SUP=plms`)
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

## Checked on the author machine only (not in the clean user)
- Error paths when PLMS is missing: `make deploy` with an SDP without PLMS stops with an error naming the SDP packages and `RG_SUP=builtin`; `make test` with PLMS removed from the VM stops at once (`supervisor: QNX PLMS not found ...`, `rg_test: supervisor exited (status 3)`), exit 1, nothing left running.
- Longer short runs with the PLMS default: `make bench N=4`, `make c4 N=3 REPS=1`, `make c8 N=3 REPS=1` all PASS (README "Verification status").

## Not verified
- A new QNX SDP installation, myQNX account and license activation, and whether a fresh SDP install includes the PLMS packages by default (ours does; installed together with the SDP). Documented only.
- The PLMS configuration (`scripts/rg_plms.cfg`) against QNX documentation: its syntax was inferred from `plms -d` and the binary because the SDP has no PLMS documentation or example. Only the dry run and the measured behaviour were checked.
- A different OS install (new WSL distro / Ubuntu 22.04 / native Linux). Same distro, same apt packages, same kernel; a second user does not rule out dependence on system-wide state (apt packages already present, libvirt `virbr0`). `make setup-host` therefore did not exercise a real package install or the `wsl --shutdown` group step.
- Full-size runs (`make bench` n=20, `make c4` 30x3, `make c7`, `make c8` 30x3) with the PLMS default: the published bench / C4 / C7 tables were measured with the own-supervisor restart (`RG_SUP=builtin`); only short runs were repeated with PLMS. `make c7` was not run in this test.
- aarch64 build, real hardware, Windows-native or macOS hosts. Clone from a local path, not a remote.

## Earlier pass (2026-12-04/05, commit 08efc95, own-supervisor restart default)
Same procedure: setup-host, setup-vm, vm-start, deploy, test (3/3), `clean_install_test.sh`, demo, `make bench N=2`, `make c4 N=2 REPS=1` all PASS (also `make bench N=4`, `make c4 N=3 REPS=1`). Problems found then and fixed: (1) `make setup-host`'s apt upgrade of QEMU cleared the `qemu-bridge-helper` setuid bit, so the VM got no network (now handled by `setup_host.sh`, fast failure in `vm.sh`); (2) `make bench` / `make c4` overwrote the committed results (now write to untracked `results/run/`); (3) README verification text and time estimates fixed; (4) install notes on groups, `QNX_SDP` readability and git "dubious ownership" added.

## Problems found in this pass
None in the clean-user run. Found and fixed during development of the change, before the commit: in a first version a missing PLMS on the VM left `make test` hanging (processes started before the failure kept the ssh session open); the supervisor now checks PLMS before starting anything, and the test harness stops at once when the stack does not come up.
