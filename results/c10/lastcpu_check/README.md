# Is the kernel's `last_cpu` an execution record? (checked 2026-12-07, before the C10 runs)

`lastcpu_check.c` (QNX 8.0, 4 vCPUs, boot image with clusters 0x3 / 0xc): 4 threads pinned to cores 0-1 (runmask and inherit mask 0x3) sleep
0.3-0.5 ms, then ask the kernel which CPU they execute on (`SchedGetCpuNum()`), read their own `last_cpu` (procfs `DCMD_PROC_TIDSTATUS`), and ask
`SchedGetCpuNum()` again; 2 busy threads on cores 2-3, 2 on 0-1, 2 unpinned. The main thread (priority 60) samples the 4 pinned threads every
2 ms and also notes their state. Built with `qcc -Vgcc_ntox86_64 -O1`. Output (`output.txt`, 30 s):

- `SchedGetCpuNum()` before and after: 0 times on core 2-3 (of about 2 x 111,000 calls).
- Own `last_cpu` read in between: 134 of 111,413 on core 2-3; the external sampler: 15 of 37,932 on core 2-3.
- External samples taken while the thread was RUNNING: 5,092, of which 0 on core 2-3.

So for a thread that is blocked (here: waiting for the reply of the procfs call), `last_cpu` sometimes names a CPU the thread did not execute
on (presumably the CPU where the kernel last handled it). `rg_ctl cpus` therefore counts, for C10-3, the samples where the thread was RUNNING
(executing at that instant) and prints the all-state counts separately as information.
