#pragma once
// [debug] spin_probe=1 starts a watchdog that finds busy loops. Every 10 s, a thread that used >= 8 s of CPU is sampled
// 20 times, 25 ms apart, and its EIP and first return addresses are logged. At most 2 reports per thread, 8 in total.
void RsxrSpinProbe_Start();
