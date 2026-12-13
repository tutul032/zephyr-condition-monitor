// SPDX-License-Identifier: Apache-2.0

#include "control/status.hpp"

#include <zephyr/kernel.h>
#include <zephyr/spinlock.h>

namespace control {

namespace {

k_spinlock lock;
Snapshot current;

} // namespace

void publish(const Snapshot &s)
{
	const k_spinlock_key_t key = k_spin_lock(&lock);
	current = s;
	k_spin_unlock(&lock, key);
}

Snapshot snapshot()
{
	const k_spinlock_key_t key = k_spin_lock(&lock);
	const Snapshot s = current;
	k_spin_unlock(&lock, key);
	return s;
}

} // namespace control
