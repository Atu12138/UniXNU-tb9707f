// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <IOKit/IOLib.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <kern/clock.h>
#include <libkern/c++/OSSharedPtr.h>
#include <libkern/c++/OSMetaClass.h>
#include <mach/kmod.h>
#include <string.h>
#include "ShengAudioAbi.h"

extern kmod_info_t g_kernel_kmod_info;

extern "C" void native_audio_service_static_init(void) __asm__("__GLOBAL__sub_I_ShengAudioService.cpp");
extern "C" void sheng_audio_service_start(void);
extern "C" volatile int32_t native_audio_service[8];
extern "C" size_t qcom_usb_debug_write(const void *buf, size_t len) __attribute__((weak_import));

static IOBufferMemoryDescriptor *g_ctl_mem = nullptr;
static IOBufferMemoryDescriptor *g_out_mem = nullptr;
static IOBufferMemoryDescriptor *g_in_mem  = nullptr;
static ShengAudioControl *g_ctl = nullptr;
static int16_t *g_out_ring = nullptr;
static volatile uint32_t g_audio_want = 0;

extern "C" IOBufferMemoryDescriptor *sheng_audio_memory(uint32_t type) {
    IOBufferMemoryDescriptor *m = nullptr;
    if (type == ShengAudioMemoryControl) m = g_ctl_mem;
    else if (type == ShengAudioMemoryOutput) m = g_out_mem;
    else if (type == ShengAudioMemoryInput)  m = g_in_mem;
    if (m) m->retain();
    return m;
}

extern "C" int sheng_audio_request(uint32_t selector) {
    if (selector == ShengAudioStartOutput) {
        if (g_ctl && !(g_audio_want & ShengAudioOutputRunning)) {
            g_ctl->out_seq++;
            __asm__ volatile("dmb sy" ::: "memory");
            g_ctl->out_frames = 0;
            g_ctl->out_written = 0;
            g_ctl->out_anchor_host = mach_absolute_time();
            __asm__ volatile("dmb sy" ::: "memory");
            g_ctl->out_seq++;
            g_ctl->state |= ShengAudioOutputRunning;
        }
        g_audio_want |= ShengAudioOutputRunning;
        return 0;
    }
    if (selector == ShengAudioStopOutput) {
        g_audio_want &= ~ShengAudioOutputRunning;
        if (g_ctl) g_ctl->state &= ~ShengAudioOutputRunning;
        return 0;
    }
    /* Capture not implemented yet on Y700; refuse cleanly */
    return -1;
}

extern "C" uint64_t y700_audio_now_ticks(void) {
    return mach_absolute_time();
}

static void bridge_log(const char *s) {
    if (&qcom_usb_debug_write && s) qcom_usb_debug_write(s, strlen(s));
}

extern "C" int y700_audio_bridge_start(void **ctl_out, int16_t **ring_out, volatile uint32_t **want_out) {
    bridge_log("ADSP700 brg[1] alloc\n");
    const size_t out_bytes = (size_t)SHENG_AUDIO_RING_FRAMES * SHENG_AUDIO_OUT_CHANNELS * sizeof(int16_t);
    g_ctl_mem = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task, kIODirectionInOut | kIOMemoryKernelUserShared, 4096u, 4096u);
    g_out_mem = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task, kIODirectionInOut | kIOMemoryKernelUserShared, out_bytes, 4096u);
    g_in_mem  = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task, kIODirectionInOut | kIOMemoryKernelUserShared, 4096u, 4096u);
    if (!g_ctl_mem || !g_out_mem || !g_in_mem) {
        bridge_log("ADSP700 brg alloc_fail\n");
        return -1;
    }
    g_ctl = reinterpret_cast<ShengAudioControl *>(g_ctl_mem->getBytesNoCopy());
    g_out_ring = reinterpret_cast<int16_t *>(g_out_mem->getBytesNoCopy());
    void *in_va = g_in_mem->getBytesNoCopy();
    if (!g_ctl || !g_out_ring || !in_va) {
        bridge_log("ADSP700 brg va_fail\n");
        return -2;
    }
    memset(g_ctl, 0, 4096u);
    memset(g_out_ring, 0, out_bytes);
    memset(in_va, 0, 4096u);

    mach_timebase_info_data_t tb = {0, 0};
    clock_timebase_info(&tb);
    const uint64_t hz = (tb.numer && tb.denom) ? (1000000000ULL * tb.denom / tb.numer) : 19200000ULL;
    g_ctl->magic = SHENG_AUDIO_MAGIC;
    g_ctl->version = SHENG_AUDIO_VERSION;
    g_ctl->rate = SHENG_AUDIO_RATE;
    g_ctl->out_channels = SHENG_AUDIO_OUT_CHANNELS;
    g_ctl->in_channels = SHENG_AUDIO_IN_CHANNELS;
    g_ctl->period_frames = SHENG_AUDIO_PERIOD_FRAMES;
    g_ctl->ring_frames = SHENG_AUDIO_RING_FRAMES;
    g_ctl->lead_frames = 30u * SHENG_AUDIO_PERIOD_FRAMES; /* 300 ms */
    g_ctl->state = ShengAudioOutputReady;
    g_ctl->ticks_per_frame_q32 = (hz << 32) / SHENG_AUDIO_RATE;
    g_ctl->out_anchor_host = mach_absolute_time();

    bridge_log("ADSP700 brg[2] static_init\n");
    void *mod_handle = OSMetaClass::preModLoad(g_kernel_kmod_info.name);
    if (!mod_handle) {
        bridge_log("ADSP700 brg preModLoad_fail\n");
        return -3;
    }
    native_audio_service_static_init();
    if (OSMetaClass::postModLoad(mod_handle)) {
        bridge_log("ADSP700 brg postModLoad_fail\n");
        return -4;
    }
    bridge_log("ADSP700 brg[3] service_start\n");
    sheng_audio_service_start();
    bridge_log("ADSP700 brg[4] done\n");

    if (ctl_out)  *ctl_out  = g_ctl;
    if (ring_out) *ring_out = g_out_ring;
    if (want_out) *want_out = &g_audio_want;
    return (native_audio_service[0] == 1) ? 0 : (int)native_audio_service[0];
}

extern "C" void y700_audio_bridge_stats(int32_t out[6]) {
    for (int i = 0; i < 6; i++) out[i] = native_audio_service[i];
}
