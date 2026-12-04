# Rearview Guard. Run inside WSL2 Ubuntu / Ubuntu with the QNX SDP 8.0 installed (see README).
.PHONY: help build vm-start vm-stop deploy demo test bench c4 c7 c8 clean setup-host setup-vm
help:
	@echo "make setup-host | setup-vm | vm-start | build | deploy | demo | test | bench | c4 | c7 | c8 | vm-stop | clean"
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
clean:        ; rm -rf build results/smoke
