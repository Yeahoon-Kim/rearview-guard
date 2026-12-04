# Install and clean-install test

## Requirements
- Ubuntu 22.04 or newer, or Windows 11 + WSL2 with Ubuntu (tested: WSL2 Ubuntu 26.04, QEMU 10.2 with KVM, Python 3.14). Any Python 3.8+ works (standard library only).
- **QNX Software Development Platform 8.0** (host tools: `qcc`, `mkqnximage`, QEMU target images), installed at `~/qnx800` or pointed to by `QNX_SDP`. The free non-commercial QNX license (myQNX account) is enough. Not redistributed here; install it yourself.
- `/dev/kvm` recommended (without it the VM is slow and timing results are not meaningful).
- An ed25519 ssh key (`~/.ssh/id_ed25519.pub`; `scripts/setup_host.sh` creates one) - it is installed for root in the VM image.
- Your user must be in the `kvm` and `libvirt` groups (`make setup-host` adds them; then restart the shell, in WSL `wsl --shutdown`). Set `QNX_SDP` if the SDP is not in `~/qnx800` (e.g. `export QNX_SDP=/opt/qnx800`); it must be readable by your user.
- Ports: UDP 7830 and TCP 7831 free on the host; the VM uses the libvirt default network (host seen as 192.168.122.1; override with `RG_HOST_IP`).

## Steps
```
git clone <this repository> rearview-guard && cd rearview-guard
make setup-host      # apt packages (sudo), ssh key; checks the SDP
make setup-vm        # mkqnximage QNX 8.0 x86_64 QEMU VM in ~/qnxvm (a few seconds to minutes)
make vm-start        # boots the VM (about 1 min), prints its IP
make deploy          # builds with qcc and copies the binaries to the VM
make test            # about 1 to 2 minutes, prints PASS/FAIL lines, exit code 0 = all passed
make demo            # then open http://localhost:7831
make bench           # isolated vs monolithic table, a few minutes (make bench N=4: short run, about 3 min)
make c4              # C4 matrix (30 x 3), about 90 minutes in short chunks (make c4 N=3 REPS=1: about 3 min)
make vm-stop
```

## Clean-install test procedure
Purpose: prove the repository works from a fresh checkout, not only in the author's working directory.
1. On a machine (or fresh WSL distro) with only the QNX SDP 8.0 installed, `git clone` the repository into an empty directory.
2. Run `make setup-host setup-vm vm-start`, then `make deploy test`. All three PASS lines must appear and `make test` must exit 0.
3. Run `make demo` once and watch http://localhost:7831: picture in steps 2-5, red CAMERA FAULT banner in steps 6-7, no picture in step 8 (monolithic baseline).
4. `scripts/clean_install_test.sh` automates the checkout, build, deploy and test part (steps 1-2 without creating the VM): it copies the tracked files into a temporary directory, builds there and runs `make test` against the running VM.

What was verified so far: `docs/install_test_report.md` and README "Verification status". `make bench` and `make c4` write to `results/run/` (not tracked); the committed `results/bench` and `results/c4` are the published measurement and are not overwritten.

## Troubleshooting
- `vm-start` prints `IP=none` and `~/qnxvm/output/run.log` says `qemu-bridge-helper not setuid` or `Unable to configure networking`: run `make setup-host` again (it sets the helper setuid root, adds `allow virbr0` to `/etc/qemu/bridge.conf` and starts the libvirt default network). An `apt` upgrade of QEMU resets the setuid bit, so this can come back after updates.
- `make deploy` says `VM not running`: `make vm-start`; the IP changes between boots, scripts look it up each time.
- `git clone` of a repository owned by another Linux user fails with "dubious ownership": `git config --global --add safe.directory <path>`.
- Port 7830/7831 busy (an earlier viewer): `pkill -f host/viewer.py`.
