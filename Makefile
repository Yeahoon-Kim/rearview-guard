# Rearview Guard. Run inside WSL2 Ubuntu / Ubuntu with the QNX SDP 8.0 installed (see README).
# RG_SUP=plms (default): QNX PLMS restarts the camera driver; `make deploy` copies PLMS from the SDP to the VM.
# RG_SUP=builtin: our supervisor restarts it itself (the configuration of the published bench/C4/C7 tables).
#   e.g.  make deploy test RG_SUP=builtin      (c8 always runs both configurations)
RG_SUP ?= plms
# RG_SCREEN=auto (default): also draw the rear view into a QNX Screen window (screen-sw virtual display, view via VNC to the VM
#   port 5900) if `make deploy` found Screen in the SDP; otherwise run without it. RG_SCREEN=on: Screen required. RG_SCREEN=off: never.
RG_SCREEN ?= auto
# RG_AI=auto (default): optional AI obstacle distance (ai_dist + dist_tx) if `make deploy` found the model (copied from ~/dl, see
#   docs/install.md); otherwise run without it. RG_AI=on: AI required. RG_AI=off: never. `make c9` sets it per condition itself.
RG_AI ?= auto
# RG_DEPTH=auto (default): optional depth distance (ai_depth, walls / posts) if `make deploy` found the model (copied from ~/cnnqnx or ~/dl
#   into the VM's RAM file system; gone after a VM reboot until the next deploy). RG_DEPTH=on: required. RG_DEPTH=off: never.
#   `make c9c` sets it per condition itself.
RG_DEPTH ?= auto
export RG_AI
export RG_DEPTH
export RG_SCREEN
export RG_SUP
.PHONY: help build vm-start vm-stop deploy demo test bench c4 c7 c8 c9 c9b c9c clean setup-host setup-vm
help:
	@echo "make setup-host | setup-vm | vm-start | build | deploy | demo | test | bench | c4 | c7 | c8 | c9 | c9b | c9c | vm-stop | clean   [RG_SUP=plms|builtin, now: $(RG_SUP); RG_SCREEN=auto|on|off, now: $(RG_SCREEN); RG_AI=auto|on|off, now: $(RG_AI); RG_DEPTH=auto|on|off, now: $(RG_DEPTH)]"
setup-host:   ; bash scripts/setup_host.sh
setup-vm:     ; bash scripts/setup_vm.sh
vm-start:     ; bash scripts/vm.sh start
vm-stop:      ; bash scripts/vm.sh stop
build:        ; bash scripts/build.sh
deploy: build ; bash scripts/deploy.sh
demo:         ; bash scripts/demo.sh
test:         ; bash scripts/smoke.sh
bench:        ; bash scripts/bench.sh $(or $(N),20)
c4:           ; bash scripts/c4.sh $(or $(N),30) $(or $(REPS),3)
c7:           ; bash scripts/c7.sh $(or $(N),30) $(or $(REPS),3)
c8:           ; bash scripts/c8.sh $(or $(N),30) $(or $(REPS),3)
c9:           ; bash scripts/c9.sh $(or $(N),30) $(or $(REPS),3)
# C9b control test: the AI inside rear_view (RG_AI=inline, set by the script itself; never the default). About 35 min.
c9b:          ; bash scripts/c9b.sh $(or $(N),30) $(or $(REPS),1)
# C9c: depth distance (ai_depth) next to ai_dist; D0 both off, D1 both on, depth faults D-crash/D-spin/D-block/D-mem. About 2 h.
c9c:          ; bash scripts/c9c.sh $(or $(N),30) $(or $(REPS),3)
clean:        ; rm -rf build results/smoke
