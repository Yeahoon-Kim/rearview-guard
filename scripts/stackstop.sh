#!/usr/bin/env bash
# Stop every Rearview Guard process on the VM, PLMS first so it cannot restart cam_drv (the VM image has no other PLMS).
source "$(dirname "$0")/env.sh"
vm_ssh "slay -9 -f plms 2>/dev/null; slay -f supervisor gear_svc cam_drv rear_view infotainment rg_test hog plms screen_view ai_dist ai_depth dist_tx can_vloop rear_view_inline 2>/dev/null; sleep 0.3; slay -9 -f supervisor gear_svc cam_drv rear_view infotainment rg_test hog plms screen_view ai_dist ai_depth dist_tx can_vloop rear_view_inline 2>/dev/null; exit 0"
