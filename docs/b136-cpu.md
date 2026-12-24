# Y700 native interprocessor interrupts
2026-12-17, iPadOS 17.7.11 21H461, boot_b b136 SHA256 d4fcffcb2f9e3675e9f7b0d8b26961bf5659bd0740d00e2a682d00e683648ddd

Host builds b134, b135 and b136 used scripts under the matching Mac build directories. The b135 build reapplied tb9707f-secondary-start.patch. The b136/from133r.patch change set was verified by a reverse and forward application on source copies.

Device b134 changed armcpu-spi-ipi from 1 to 0 with armcpu-self-ipi and armcpu-edge enabled. All eight native SGI counters advanced under load and at idle. b135-test recorded 120897 sends and 119165 receives over the sampled window. These counters alone cannot measure delivery loss.

Windows outputs/b136-test.log and b136-speed.log recorded 28 simulated scrolls, successful desktop return, 2912 sustained contact frame intervals below 40 ms and no storage error. Simulated moves targeted 120 Hz in b136 and 60 Hz in b135. Each interval was classified at flip time. This measures frame cadence during synthetic motion. The first flip may display content queued before the gesture. Physical contact latency, panel quality and sleep remain unverified.
