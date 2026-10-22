// SPDX-License-Identifier: GPL-2.0
/*
 * PlayStation Vita SoC (CXD5441GG) CPUFreq Driver
 *
 * Provides dynamic CPU frequency scaling for ARM Cortex-A9 MPCore
 * across operating points: 111 MHz, 166 MHz, 222 MHz, 333 MHz, 444 MHz
 * using Pervasive BaseClk hardware registers (0xE3103000).
 */

#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <linux/cpufreq.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>

#define VITA_PERVASIVE_BASECLK_PA	0xE3103000
#define VITA_PERVASIVE_BASECLK_SIZE	0x1000

/* Register offsets within BaseClk block */
#define VITA_BASECLK_ARM_MULT_OFFSET	0x000
#define VITA_BASECLK_ARM_DIV_OFFSET	0x004

#define TRANSITION_LATENCY_NS		50000 /* 50 microseconds */

static void __iomem *vita_baseclk_base;

/*
 * PS Vita BaseClk Core Multiplier Register (0xE3103000):
 * The input is ~27.777778 MHz (250 MHz / 9).
 * The register value is an index selecting the PLL multiplier:
 *   Value 4: x4  -> 111.11 MHz (~111 MHz)
 *   Value 5: x6  -> 166.66 MHz (~166 MHz)
 *   Value 6: x8  -> 222.22 MHz (~222 MHz)
 *   Value 7: x12 -> 333.33 MHz (~333 MHz, default baseline)
 *   Value 8: x16 -> 444.44 MHz (~444 MHz, high-performance)
 *
 * Register 0xE3103004 is the clock divisor (set to 0 for divide by 1).
 */
static struct cpufreq_frequency_table vita_freq_table[] = {
	{ .driver_data = 4, .frequency = 111000 },
	{ .driver_data = 5, .frequency = 166000 },
	{ .driver_data = 6, .frequency = 222000 },
	{ .driver_data = 7, .frequency = 333000 },
	{ .driver_data = 8, .frequency = 444000 },
	{ .driver_data = 0, .frequency = CPUFREQ_TABLE_END },
};

static unsigned int vita_cpufreq_get(unsigned int cpu)
{
	u32 mult;

	if (!vita_baseclk_base)
		return 333000;

	mult = readl(vita_baseclk_base + VITA_BASECLK_ARM_MULT_OFFSET) & 0x1F;
	switch (mult) {
	case 4:
		return 111000;
	case 5:
		return 166000;
	case 6:
		return 222000;
	case 7:
	case 10:
		return 333000;
	case 8:
	case 14:
		return 444000;
	case 9:
		return 500000;
	default:
		return 333000;
	}
}

static int vita_cpufreq_target_index(struct cpufreq_policy *policy,
				     unsigned int index)
{
	u32 mult = vita_freq_table[index].driver_data;

	if (!vita_baseclk_base)
		return -ENODEV;

	/* Write multiplier to Pervasive BaseClk register */
	writel(mult, vita_baseclk_base + VITA_BASECLK_ARM_MULT_OFFSET);

	/* Ensure divisor is set to 0 (divide by 1) */
	writeb(0, vita_baseclk_base + VITA_BASECLK_ARM_DIV_OFFSET);

	/* Flush write buffer */
	readl(vita_baseclk_base + VITA_BASECLK_ARM_MULT_OFFSET);

	return 0;
}

static int vita_cpufreq_init(struct cpufreq_policy *policy)
{
	/* All 4 Cortex-A9 cores share the same clock domain */
	cpumask_setall(policy->cpus);

	policy->cpuinfo.transition_latency = TRANSITION_LATENCY_NS;

	cpufreq_generic_init(policy, vita_freq_table, TRANSITION_LATENCY_NS);

	policy->cur = vita_cpufreq_get(policy->cpu);

	pr_info("CPU%u initialized at %u MHz\n", policy->cpu, policy->cur / 1000);
	return 0;
}

static void vita_cpufreq_exit(struct cpufreq_policy *policy)
{
}

static struct cpufreq_driver vita_cpufreq_driver = {
	.flags		= CPUFREQ_NEED_INITIAL_FREQ_CHECK,
	.verify		= cpufreq_generic_frequency_table_verify,
	.target_index	= vita_cpufreq_target_index,
	.get		= vita_cpufreq_get,
	.init		= vita_cpufreq_init,
	.exit		= vita_cpufreq_exit,
	.attr		= cpufreq_generic_attr,
	.name		= "vita-cpufreq",
};

static int __init vita_cpufreq_driver_init(void)
{
	int ret;

	if (!of_machine_is_compatible("vita,vita"))
		return -ENODEV;

	vita_baseclk_base = ioremap(VITA_PERVASIVE_BASECLK_PA, VITA_PERVASIVE_BASECLK_SIZE);
	if (!vita_baseclk_base) {
		pr_err("Failed to map Pervasive BaseClk registers at 0x%08X\n",
		       VITA_PERVASIVE_BASECLK_PA);
		return -ENOMEM;
	}

	/* Initialize hardware clock directly to 444 MHz high-performance mode (value 8 = x16) */
	writel(8, vita_baseclk_base + VITA_BASECLK_ARM_MULT_OFFSET);
	writeb(0, vita_baseclk_base + VITA_BASECLK_ARM_DIV_OFFSET);
	readl(vita_baseclk_base + VITA_BASECLK_ARM_MULT_OFFSET);

	ret = cpufreq_register_driver(&vita_cpufreq_driver);
	if (ret) {
		pr_err("Failed to register cpufreq driver: %d\n", ret);
		iounmap(vita_baseclk_base);
		vita_baseclk_base = NULL;
		return ret;
	}

	pr_info("PlayStation Vita CPUFreq driver registered (111-444 MHz)\n");
	return 0;
}
module_init(vita_cpufreq_driver_init);

static void __exit vita_cpufreq_driver_exit(void)
{
	cpufreq_unregister_driver(&vita_cpufreq_driver);
	if (vita_baseclk_base) {
		iounmap(vita_baseclk_base);
		vita_baseclk_base = NULL;
	}
}
module_exit(vita_cpufreq_driver_exit);

MODULE_AUTHOR("DevWithZachary");
MODULE_DESCRIPTION("PlayStation Vita CPUFreq Driver");
MODULE_LICENSE("GPL");
