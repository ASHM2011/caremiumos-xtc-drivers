/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Linux 5.4 compatibility shims for the backported AW88261 codec driver.
 * Provides only the small set of 6.x helpers used by the upstream driver.
 */
#ifndef AW88261_COMPAT_H
#define AW88261_COMPAT_H

#include <linux/device.h>
#include <linux/firmware.h>
#include <linux/mutex.h>
#include <linux/regulator/consumer.h>
#include <linux/slab.h>
#include <linux/swab.h>
#include <linux/crc32c.h>

#ifndef __counted_by
#define __counted_by(field)
#endif

#ifndef SNDRV_PCM_RATE_12000
#define SNDRV_PCM_RATE_12000 0
#endif
#ifndef SNDRV_PCM_RATE_24000
#define SNDRV_PCM_RATE_24000 0
#endif

#ifndef dev_err_probe
#define dev_err_probe(dev, err, fmt, ...) \
	({ dev_err(dev, fmt, ##__VA_ARGS__); (err); })
#endif

static inline void aw_mutex_unlock_cleanup(struct mutex **lock)
{
	mutex_unlock(*lock);
}

/* Equivalent of guard(mutex)(lock) for the rest of the current scope. */
#define AW_GUARD_LOCK(lock) \
	struct mutex *__attribute__((cleanup(aw_mutex_unlock_cleanup))) \
		__aw_guard_lock = (mutex_lock(lock), (lock))

static inline void aw_firmware_release(const struct firmware **fw)
{
	release_firmware(*fw);
}
#define AW_FREE_FIRMWARE __attribute__((cleanup(aw_firmware_release)))

static inline void aw_kfree_cleanup(void *ptr)
{
	kfree(*(void **)ptr);
}
#define AW_FREE_KMEM __attribute__((cleanup(aw_kfree_cleanup)))

static inline void swab16_array(u16 *buf, unsigned int words)
{
	unsigned int i;

	for (i = 0; i < words; i++)
		buf[i] = __swab16(buf[i]);
}

#endif /* AW88261_COMPAT_H */
