# Clean-install test report

Date: 2026-12-04/05. Commit tested: 08efc95 (first pass on 8902614 found the problems listed below).

## Environment ("as clean as this PC allows")
- Same WSL2 Ubuntu 26.04 distro (QEMU 10.2.1, Python 3.14.4, KVM) but a **new Linux user** (`rgtest`, empty home, no ssh key, no env vars, no caches, no `~/qnxvm`), created for the test and deleted afterwards.
- Fresh `git clone` of the local repository into that home; every step followed from `README.md` / `docs/install.md` literally. No file of the author's working directory was used.
- QNX SDP 8.0: **not reinstalled** (needs a myQNX account/license; not possible here). The existing SDP was exposed read-only to the new user at `/opt/qnx800` (`QNX_SDP=/opt/qnx800`, a documented override) and the author's existing license files were copied to the new user's `~/.qnx/license`.
- QNX VM image: created new with `make setup-vm` (mkqnximage) in the new user's home and booted with `make vm-start`; stopped after the test (0 qemu processes).
- UDP 7830 / TCP 7831 only.

## Results (final pass, commit 08efc95, all from a fresh clone and fresh VM image)
| step | result |
|---|---|
| `make setup-host` | PASS (2 s) |
| `make setup-vm` | PASS (2 s; the old "about 5 min" was wrong) |
| `make vm-start` | PASS (14 s, IP found) |
| `make deploy` (qcc build + scp) | PASS (1 s) |
| `make test` | PASS, exit 0, 3 of 3 checks (35 s; old text said 2 min) |
| `scripts/clean_install_test.sh` (git archive, build, deploy, test) | PASS |
| `make demo` | PASS: all 8 steps ran; viewer on http://localhost:7831 returned HTTP 200; text log showed LIVE in steps 2-5, FAULT banners in 6-7, "no video from rear_view" in step 8 |
| `make bench N=2` | PASS: isolated 100% in every row; monolithic 0% for frozen / hang / crash |
| `make c4 N=2 REPS=1` | PASS: verdict PASS (warnings in the latched rows, 0 stale / bad / repeated frames) |
Earlier on the same clean user: `make bench N=4` and `make c4 N=3 REPS=1` also PASS (n=63 per C4 row; warning 232-263 ms).

## Problems found and fixed
1. **VM did not get a network** (`qemu-bridge-helper not setuid`): `make setup-host` runs `apt-get install`, which upgraded QEMU and cleared the setuid bit; `vm-start` then waited 2 minutes and printed `IP=none`. Fix: `setup_host.sh` now sets the helper setuid, ensures `allow virbr0`, starts the libvirt default network and adds the user to `kvm`/`libvirt`; `vm.sh start` fails fast with a hint. Troubleshooting section added to `docs/install.md`.
2. **`make bench` / `make c4` overwrote the committed results** (`results/bench`, `results/c4` are tracked) and a short run mixed with old files. Fix: they now write to untracked `results/run/` (wiped at start). `make bench N=4` / `make c4 N=3 REPS=1` give short runs (Makefile variables).
3. README "Verification status" was corrupted by raw pasted command output; rewritten. Time estimates corrected (setup-vm, test).
4. Docs now state: group membership, `QNX_SDP` must be readable, git "dubious ownership" workaround.

## Not verified
- A new QNX SDP installation, myQNX account, and license activation (prerequisite, documented only; the test reused the existing SDP and a copy of the author's license).
- A different OS install (new WSL distro / Ubuntu 22.04 / native Linux). The same distro, same installed apt packages and same kernel were used; a second user does not rule out dependence on system-wide state (apt packages already present, libvirt `virbr0`).
- `make c4` full size (30 x 3, about 90 minutes) and `make bench` at n=20 on the fresh clone; only short runs.
- aarch64 build, real hardware, Windows-native or macOS hosts.
- Git: clone came from a local path, not a remote.
