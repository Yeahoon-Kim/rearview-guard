# Install and clean-install test

## Requirements
- Ubuntu 22.04 or newer, or Windows 11 + WSL2 with Ubuntu (tested: WSL2 Ubuntu 26.04, QEMU 10.2 with KVM, Python 3.14). Any Python 3.8+ works (standard library only).
- **QNX Software Development Platform 8.0** (host tools: `qcc`, `mkqnximage`, QEMU target images), installed at `~/qnx800` or pointed to by `QNX_SDP`. The free non-commercial QNX license (myQNX account) is enough. Not redistributed here; install it yourself.
- **QNX PLMS** (Process Launcher and Monitor Service) in that SDP: `target/qnx/x86_64/usr/sbin/plms`, `usr/sbin/plmsctrl`, `usr/lib/libplms.so.1`, from the SDP packages `com.qnx.qnx800.target.qplms` and `com.qnx.qnx800.target.qplms.utils` (in our SDP 8.0 install they came with the standard installation). PLMS restarts the camera driver by default; `make deploy` copies it to the VM because the mkqnximage VM image does not contain it. Nothing from the SDP is stored in this repository. If you do not have it, use `RG_SUP=builtin` (below).
- **QNX Screen** in that SDP (optional, used by default if present): `target/qnx/x86_64/sbin/screen`, `bin/vncserv`, `usr/lib/libscreen.so.1`, `usr/lib/libswblit.so*`, `lib/dll/screen-sw.so`, `lib/dll/screen-stdbuf.so` and a few libraries (list in `scripts/screen_put.sh`), plus the header `usr/include/screen/screen.h` for building `screen_view`. They are in the SDP's Screen packages (e.g. `com.qnx.qnx800.target.screen.base`, `com.qnx.qnx800.target.screen.vncserv`; present in our SDP 8.0 install). `make deploy` copies them to the VM. Without them the build skips `screen_view`, `make deploy` prints a note, and everything else (web viewer, all tests) works. No graphics driver is needed or used: Screen runs with the software blitter on a virtual display.
- **AI obstacle distance** (optional, used by default if installed): the ncnn library built for QNX and the NanoDet-Plus-m 416 model. Not in this repository (the model weights are never committed). `bash scripts/ai_download.sh` downloads the ncnn source (24.7 MB), the model (2.2 MB) and, only if no `cmake` is installed, a CMake release, into `~/dl` (outside the repository, sizes and sha256 checked; needs `curl`, `python3`); `bash scripts/build_ncnn.sh` builds ncnn for QNX into `~/cnnqnx/install-qnx-slim` (a few minutes). Then `make deploy` builds `ai_dist` and copies the model to the VM. Without these, the build prints a note, `make deploy` prints a note and everything else works (`RG_AI=off` silences the notes, `RG_AI=on` makes them errors). x86_64 only. The QNX SDP's `libcan.a` (present in SDP 8.0) is used for the virtual CAN device; without it the distance message goes over UDP.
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
bash scripts/ai_download.sh && bash scripts/build_ncnn.sh   # optional: AI obstacle distance (downloads to ~/dl, builds ncnn for QNX)
make deploy          # builds with qcc, copies the binaries, QNX PLMS and QNX Screen (from the SDP) and the AI model (from ~/dl) to the VM, dry-runs the PLMS configuration
make test            # about 1 to 2 minutes, prints PASS/FAIL lines, exit code 0 = all passed
make demo            # then open http://localhost:7831
make bench           # isolated vs monolithic table, a few minutes (make bench N=4: short run, about 3 min)
make c4              # C4 matrix (30 x 3), about 90 minutes in short chunks (make c4 N=3 REPS=1: about 3 min)
make c9              # AI distance coexistence (6 conditions x 30 x 3), about 2 hours; needs the AI installed (make c9 N=2 REPS=1: about 5 min)
make c9b             # control: the AI inside rear_view (RG_AI=inline, 4 conditions x 30), about 35 minutes; needs the AI installed
make vm-stop
```
Restart option: by default (`RG_SUP=plms`) QNX PLMS restarts the camera driver. To use our supervisor's own restart instead (no PLMS needed), add `RG_SUP=builtin` to every make command, e.g. `make deploy test demo RG_SUP=builtin`, or `export RG_SUP=builtin`. `make c8` always runs both.
AI distance option: by default (`RG_AI=auto`) `ai_dist`, `dist_tx` and the virtual CAN device `can_vloop` run if `make deploy` copied the model. The overlay appears in the web viewer and the Screen window; to see objects, use the test picture: `RG_CAM=raw:/data/home/root/rg/ai/photo.raw make demo` (the synthetic frames contain no COCO objects). Read the CAN-format messages on the VM: `/data/home/root/rg/rg_ctl canrx 2`. `RG_AI=off` disables it, `RG_AI=on` makes it mandatory. It is assistive only (camera only, COCO classes only, distance not validated): `docs/architecture.md` section 11.
QNX Screen output option: by default (`RG_SCREEN=auto`) the rear view is also drawn into a QNX Screen window in the VM (software rendering on a virtual display; there is no GPU or display driver in this setup). To see it, connect any VNC viewer to `<VM IP>:5900` (`make vm-start` prints the IP; no password), or take a PNG without a viewer: `python3 host/rfb_grab.py <VM IP> 5900 shot.png`. `RG_SCREEN=off` disables it, `RG_SCREEN=on` makes it mandatory (error if missing). It does not change the measured path (see `docs/architecture.md`, section 10).

## Clean-install test procedure
Purpose: prove the repository works from a fresh checkout, not only in the author's working directory.
1. On a machine (or fresh WSL distro) with only the QNX SDP 8.0 installed, `git clone` the repository into an empty directory.
2. Run `make setup-host setup-vm vm-start`, then `make deploy test`. `make deploy` must print `PLMS copied ... (configuration dry run OK)`; all three PASS lines must appear, the `PAR end ... cam_parent=plms` lines show that PLMS started the driver, and `make test` must exit 0.
3. Run `make demo` once and watch http://localhost:7831: picture in steps 2-5, red CAMERA FAULT banner in steps 6-7, no picture in step 8 (monolithic baseline).
4. `scripts/clean_install_test.sh` automates the checkout, build, deploy and test part (steps 1-2 without creating the VM): it copies the tracked files into a temporary directory, builds there and runs `make test` against the running VM.

What was verified so far: `docs/install_test_report.md` and README "Verification status". `make bench` and `make c4` write to `results/run/` (not tracked); the committed `results/bench` and `results/c4` are the published measurement and are not overwritten.

## Troubleshooting
- `vm-start` prints `IP=none` and `~/qnxvm/output/run.log` says `qemu-bridge-helper not setuid` or `Unable to configure networking`: run `make setup-host` again (it sets the helper setuid root, adds `allow virbr0` to `/etc/qemu/bridge.conf` and starts the libvirt default network). An `apt` upgrade of QEMU resets the setuid bit, so this can come back after updates.
- `make deploy` says `VM not running`: `make vm-start`; the IP changes between boots, scripts look it up each time.
- `git clone` of a repository owned by another Linux user fails with "dubious ownership": `git config --global --add safe.directory <path>`.
- Port 7830/7831 busy (an earlier viewer): `pkill -f host/viewer.py`.
- `make deploy` says `ERROR: QNX PLMS was not found in the QNX SDP`: install the SDP packages `com.qnx.qnx800.target.qplms` and `com.qnx.qnx800.target.qplms.utils` (QNX Software Center), check `QNX_SDP`, or use `RG_SUP=builtin`.
- `make test` says `supervisor: QNX PLMS not found in /data/home/root/rg/` and `stack did not start`: PLMS is not on the VM (e.g. a new VM image after `make deploy RG_SUP=builtin`): run `make deploy` again, or run the tests with `RG_SUP=builtin`.
- PLMS configuration: the syntax of `scripts/rg_plms.cfg` was inferred from `plms -d` and the binary because the SDP contains no PLMS documentation or example; `make deploy` checks it with `plms -d` on the VM and stops if the dry run fails.
- `make deploy` says `NOTE: QNX Screen not found in the QNX SDP`, or `make test` prints `supervisor: NOTE QNX Screen output not available`: the Screen output is skipped and everything else runs. Install the SDP Screen packages (see Requirements) and run `make deploy` again, or set `RG_SCREEN=off` to silence the note.
- `make deploy` says `NOTE: AI distance not deployed, missing: ...`, or `make test` prints `supervisor: NOTE AI distance not available`: run `bash scripts/ai_download.sh` and `bash scripts/build_ncnn.sh`, then `make deploy`; or set `RG_AI=off`. `ai_dist` logs to `/tmp/rg_ai_dist.log` on the VM (scheduling, memory limit, model load time, injected faults).
- VM `/data` is small (about 63 MB in the mkqnximage image): the AI adds about 9 MB (`ai_dist` 6.4 MB stripped, model 2.4 MB). The file system does not give back deleted space at once, so repeated deploys can temporarily need more; `df -k /data` on the VM shows the free space. `ai_dist` never writes a core file (`RLIMIT_CORE` 0).
- VNC shows "Screen is not running!" or a black picture: the Screen server is started by `screen_view` when the stack starts (`make demo` / `make test`) and is left running between runs; look at `/tmp/rg_screen_view.log` and `slog2info | grep screen` on the VM. `screen-sw error: Failed to load libyuv.so` in the system log is harmless here (only needed for YUV formats).
- `vm-start` prints `vm.sh: repaired .../disk-qemu.vmdk`: the mkqnximage disk descriptor had grown by one line per boot (QEMU writes the disk ID after the first "CID" it finds, which is "parentCID") until the disk entry was cut off and the VM could not mount `/system`. `vm.sh` now rewrites it in the standard form; the disk contents are not touched (old descriptor kept as `disk-qemu.vmdk.bak`).
