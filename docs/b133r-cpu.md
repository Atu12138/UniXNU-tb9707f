# Y700 CPU bring-up on b133r

On 2026-12-17 the TB-9707F booted iPadOS 17.7.11 21H461 from boot_b. Image SHA256 255491029a3fc294f556f68222d1bc0d48d317eaab0128307e5edbf52971ad1e.

The b131 secondary path stopped reporting at stage 11. In b132 only the boot CPU ran the payload framebuffer probe. The secondary path ran DSB, SCTLR and ISB directly. All secondaries reached stage 14 and slave_main. In b133r armcpu-edge=1 enabled scheduler initialization and the timed auto-home argument was removed to meet the 1000-byte limit. The serial client sent HOME.

Host scripts work/b132.sh, work/b133.sh and work/b133r.sh record the build steps. Mac b133r/xnu-from128.patch and board-from128.patch capture the runtime changes. The device patch series was updated after testing. Both patches round-tripped on copies. A clean rebuild remains untested.

Device logs outputs/b133r-boot.log, b133r-test.log and b133r-repeat.log show SMP127 run=7 edge=1, eight advancing timer counters and zero reported IPIs. Ten alternating Settings drags with work/bench66.py produced 73.28 and 73.36 swaps/s. CPU126 backboardd calls by CPU in the first run were 37, 19, 27, 28, 2075, 2931, 3724, 2531. The second run recorded 32, 35, 37, 28, 2311, 2779, 3667, 2414. Both runs returned to the desktop. Storage errors and copy counts remained zero. Long frame gaps remain. IPI delivery, extended stability and physical touch quality need separate checks.
