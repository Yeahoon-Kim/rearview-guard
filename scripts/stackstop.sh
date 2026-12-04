#!/usr/bin/env bash
# Stop every Rearview Guard process on the VM (does not touch anything else).
source "$(dirname "$0")/env.sh"
vm_ssh "slay -f supervisor gear_svc cam_drv rear_view infotainment rg_test hog 2>/dev/null; sleep 0.3; slay -9 -f supervisor gear_svc cam_drv rear_view infotainment rg_test hog 2>/dev/null; exit 0"
