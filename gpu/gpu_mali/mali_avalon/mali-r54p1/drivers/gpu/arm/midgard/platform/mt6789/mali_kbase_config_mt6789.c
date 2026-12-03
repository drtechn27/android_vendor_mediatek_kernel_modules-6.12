// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/ioport.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/device.h>
#include <linux/delay.h>
#include <linux/spinlock.h>
#include <linux/moduleparam.h>
#include <linux/pm_qos.h>
#include <linux/workqueue.h>
#include <mali_kbase.h>
#include <mali_kbase_defs.h>
#include <mali_kbase_config.h>
#include "mali_kbase_config_platform.h"
#include "platform/mtk_platform_common.h"
#include <ged_dvfs.h>
#include <mtk_gpufreq.h>
#if IS_ENABLED(CONFIG_MTK_AEE_IPANIC)
#include <mboot_params.h>
#endif
#if IS_ENABLED(CONFIG_MTK_GPU_SWPM_SUPPORT)
#include <mtk_gpu_power_sspm_ipi.h>
#endif

DEFINE_MUTEX(g_mfg_lock);
static int g_cur_opp_idx;

/*
 * CPU wakeup latency limit while the GPU is powered. With every CPU idle while
 * it waits for a frame, the SoC drops into system_bus (4.1 ms exit) between GPU
 * jobs and GPU throughput falls by about 35% on 6.12. gpu_on_latency_us keeps
 * the CPUs out of mcusysoff and deeper (>= 1050 us) whenever the GPU is on.
 * When the GPU runs at or above gpu_busy_freq_khz, gpu_busy_latency_us also
 * keeps them out of cpu-off/cluster-off (150/350 us). 0 disables a limit.
 */
static int gpu_on_latency_us = 1000;
module_param(gpu_on_latency_us, int, 0644);
MODULE_PARM_DESC(gpu_on_latency_us, "CPU wakeup latency limit while the GPU is powered, us (0 = off)");
static int gpu_busy_latency_us = 100;
module_param(gpu_busy_latency_us, int, 0644);
MODULE_PARM_DESC(gpu_busy_latency_us, "CPU wakeup latency limit while the GPU runs at >= gpu_busy_freq_khz, us (0 = off)");
static int gpu_busy_freq_khz = 700000;
module_param(gpu_busy_freq_khz, int, 0644);
MODULE_PARM_DESC(gpu_busy_freq_khz, "GPU frequency from which gpu_busy_latency_us applies, kHz");
static struct pm_qos_request gpu_on_qos;
static int gpu_qos_cur = PM_QOS_DEFAULT_VALUE;
static bool gpu_powered;
static int gpu_off_release_ms = 100;
module_param(gpu_off_release_ms, int, 0644);
MODULE_PARM_DESC(gpu_off_release_ms, "keep the latency limit this long after GPU power-off, ms");

static void gpu_on_qos_release(struct work_struct *w)
{
	mutex_lock(&g_mfg_lock);
	if (gpu_powered) {
		mutex_unlock(&g_mfg_lock);
		return;
	}
	if (cpu_latency_qos_request_active(&gpu_on_qos))
		cpu_latency_qos_update_request(&gpu_on_qos, PM_QOS_DEFAULT_VALUE);
	WRITE_ONCE(gpu_qos_cur, PM_QOS_DEFAULT_VALUE);
	mutex_unlock(&g_mfg_lock);
}
static DECLARE_DELAYED_WORK(gpu_on_qos_work, gpu_on_qos_release);

/* called with g_mfg_lock held */
static void gpu_on_qos_set(bool on)
{
	int lat = gpu_on_latency_us;

	gpu_powered = on;
	if (!cpu_latency_qos_request_active(&gpu_on_qos))
		return;
	if (on) {
		cancel_delayed_work(&gpu_on_qos_work);
		if (gpu_busy_latency_us > 0 &&
		    gpufreq_get_cur_freq(TARGET_DEFAULT) >= (unsigned int)gpu_busy_freq_khz)
			lat = gpu_busy_latency_us;
		if (lat > 0 && lat != gpu_qos_cur) {
			cpu_latency_qos_update_request(&gpu_on_qos, lat);
			WRITE_ONCE(gpu_qos_cur, lat);
		}
	} else {
		mod_delayed_work(system_wq, &gpu_on_qos_work,
				 msecs_to_jiffies(max(gpu_off_release_ms, 0)));
	}
}

enum gpu_dvfs_status_step {
	GPU_DVFS_STATUS_STEP_1 = 0x1,
	GPU_DVFS_STATUS_STEP_2 = 0x2,
	GPU_DVFS_STATUS_STEP_3 = 0x3,
	GPU_DVFS_STATUS_STEP_4 = 0x4,
	GPU_DVFS_STATUS_STEP_5 = 0x5,
	GPU_DVFS_STATUS_STEP_6 = 0x6,
	GPU_DVFS_STATUS_STEP_7 = 0x7,
	GPU_DVFS_STATUS_STEP_8 = 0x8,
	GPU_DVFS_STATUS_STEP_9 = 0x9,
	GPU_DVFS_STATUS_STEP_A = 0xA,
	GPU_DVFS_STATUS_STEP_B = 0xB,
	GPU_DVFS_STATUS_STEP_C = 0xC,
	GPU_DVFS_STATUS_STEP_D = 0xD,
	GPU_DVFS_STATUS_STEP_E = 0xE,
	GPU_DVFS_STATUS_STEP_F = 0xF,
};

static inline void gpu_dvfs_status_footprint(enum gpu_dvfs_status_step step)
{
#if IS_ENABLED(CONFIG_MTK_AEE_IPANIC)
	aee_rr_rec_gpu_dvfs_status(step |
				(aee_rr_curr_gpu_dvfs_status() & 0xF0));
#endif
}

static inline void gpu_dvfs_status_reset_footprint(void)
{
#if IS_ENABLED(CONFIG_MTK_AEE_IPANIC)
	aee_rr_rec_gpu_dvfs_status(0);
#endif
}

static int pm_callback_power_on_nolock(struct kbase_device *kbdev)
{
#if defined(CONFIG_MTK_GPUFREQ_V2)
	if (mtk_common_gpufreq_bringup()) {
		mtk_common_pm_mfg_active();
		return 0;
	}

	if (!gpufreq_power_ctrl_enable()) {
		mtk_common_pm_mfg_active();
#if IS_ENABLED(CONFIG_MALI_MIDGARD_DVFS) && IS_ENABLED(CONFIG_MALI_MTK_DVFS_POLICY)
		ged_dvfs_gpu_clock_switch_notify(GED_POWER_ON);
#endif
		return 0;
	}
#endif /* CONFIG_MTK_GPUFREQ_V2 */

	if (mtk_common_pm_is_mfg_active())
		return 0;

	dev_dbg(kbdev->dev, "GPU PM Callback - Active");

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_1);

	/* on,off/ SWCG(BG3D)/ MTCMOS/ BUCK */
#if defined(CONFIG_MTK_GPUFREQ_V2)
	if (gpufreq_power_control(GPU_PWR_ON) < 0) {
		dev_info(kbdev->dev, "GPU PM Callback - Power On Failed");
		return 1;
	}
#endif /* CONFIG_MTK_GPUFREQ_V2 */

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_2);

#if defined(CONFIG_MTK_GPUFREQ_V2)
	/* 6.12 gpufreq_v2_legacy */
#endif /* CONFIG_MTK_GPUFREQ_V2 */

	/* set a flag to enable GPU DVFS */
	mtk_common_pm_mfg_active();

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_3);

	/* resume frequency */
	mtk_common_gpufreq_commit(g_cur_opp_idx);

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_4);

#if IS_ENABLED(CONFIG_MALI_MIDGARD_DVFS) && IS_ENABLED(CONFIG_MALI_MTK_DVFS_POLICY)
	ged_dvfs_gpu_clock_switch_notify(GED_POWER_ON);
#endif

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_5);

	return 0;
}

static void pm_callback_power_off_nolock(struct kbase_device *kbdev)
{
	/* Keep MFG powered on during bringup to prevent AXI bus hang / WDT reset on GPU idle */
	return;
#if defined(CONFIG_MTK_GPUFREQ_V2)
	if (mtk_common_gpufreq_bringup())
		return;

	if (!gpufreq_power_ctrl_enable())
		return;
#endif /* CONFIG_MTK_GPUFREQ_V2 */

	if (!mtk_common_pm_is_mfg_active())
		return;

	dev_dbg(kbdev->dev, "GPU PM Callback - Idle");

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_6);

#if IS_ENABLED(CONFIG_MALI_MIDGARD_DVFS) && IS_ENABLED(CONFIG_MALI_MTK_DVFS_POLICY)
	ged_dvfs_gpu_clock_switch_notify(GED_POWER_OFF);
#endif

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_7);

	/* set a flag to disable GPU DVFS */
	mtk_common_pm_mfg_idle();

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_8);

	/* suspend frequency */
	g_cur_opp_idx = mtk_common_ged_dvfs_get_last_commit_idx();

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_9);

	/* check MFG bus if idle */
#if defined(CONFIG_MTK_GPUFREQ_V2)
	/* 6.12 gpufreq_v2_legacy */
#endif /* CONFIG_MTK_GPUFREQ_V2 */

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_A);

	/* on,off/ SWCG(BG3D)/ MTCMOS/ BUCK */
#if defined(CONFIG_MTK_GPUFREQ_V2)
	if (gpufreq_power_control(GPU_PWR_OFF) < 0) {
		dev_info(kbdev->dev, "GPU PM Callback - Power Off Failed");
		return;
	}
#endif /* CONFIG_MTK_GPUFREQ_V2 */

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_B);
}

static int pm_callback_power_on(struct kbase_device *kbdev)
{
	int ret = 0;

	mutex_lock(&g_mfg_lock);
	gpu_on_qos_set(true);
	ret = pm_callback_power_on_nolock(kbdev);
#if IS_ENABLED(CONFIG_MTK_GPU_SWPM_SUPPORT)
	MTKGPUPower_model_resume();
#endif
	mutex_unlock(&g_mfg_lock);

	return ret;
}

static void pm_callback_power_off(struct kbase_device *kbdev)
{
	mutex_lock(&g_mfg_lock);
#if IS_ENABLED(CONFIG_MTK_GPU_SWPM_SUPPORT)
	MTKGPUPower_model_suspend();
#endif
	pm_callback_power_off_nolock(kbdev);
	gpu_on_qos_set(false);
	mutex_unlock(&g_mfg_lock);
}

static void pm_callback_power_suspend(struct kbase_device *kbdev)
{
	mutex_lock(&g_mfg_lock);

	dev_info(kbdev->dev, "GPU PM Callback - Suspend");

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_E);

	mutex_unlock(&g_mfg_lock);
}

static void pm_callback_power_resume(struct kbase_device *kbdev)
{
	mutex_lock(&g_mfg_lock);

	dev_info(kbdev->dev, "GPU PM Callback - Resume");

	gpu_dvfs_status_footprint(GPU_DVFS_STATUS_STEP_F);

	mutex_unlock(&g_mfg_lock);
}

struct kbase_pm_callback_conf pm_callbacks = {
	.power_on_callback = pm_callback_power_on,
	.power_off_callback = pm_callback_power_off,
	.power_suspend_callback  = pm_callback_power_suspend,
	.power_resume_callback = pm_callback_power_resume,
};

#ifndef CONFIG_OF
static struct kbase_io_resources io_resources = {
	.job_irq_number = 68,
	.mmu_irq_number = 69,
	.gpu_irq_number = 70,
	.io_memory_region = {
	.start = 0xFC010000,
	.end = 0xFC010000 + (4096 * 4) - 1
	}
};
#endif /* CONFIG_OF */

static struct kbase_platform_config versatile_platform_config = {
#ifndef CONFIG_OF
	.io_resources = &io_resources
#endif
};

struct kbase_platform_config *kbase_get_platform_config(void)
{
	return &versatile_platform_config;
}

int mtk_platform_pm_init(struct kbase_device *kbdev)
{

	if (!kbdev)
		return -EINVAL;

	gpu_dvfs_status_reset_footprint();
	cpu_latency_qos_add_request(&gpu_on_qos, PM_QOS_DEFAULT_VALUE);
	dev_info(kbdev->dev, "GPU PM Callback - Initialize Done");

	return 0;
}

void mtk_platform_pm_term(struct kbase_device *kbdev)
{
	cancel_delayed_work_sync(&gpu_on_qos_work);
	if (cpu_latency_qos_request_active(&gpu_on_qos))
		cpu_latency_qos_remove_request(&gpu_on_qos);
}
