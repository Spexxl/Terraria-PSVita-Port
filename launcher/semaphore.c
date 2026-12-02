#include <errno.h>
#include <limits.h>
#include <semaphore.h>
#include <stdint.h>
#include <time.h>
#include <psp2/kernel/error.h>
#include <psp2/kernel/threadmgr.h>

/* Keep the count in the kernel. Mixing VitaSDK's fast userspace waits with
 * kernel wakeups lets the two counts diverge during Mono GC handshakes. */
static SceUID sem_id(sem_t *sem)
{
    return (SceUID)(intptr_t)*sem;
}

static int sem_result(int result)
{
    if (result >= 0)
        return 0;
    switch (result) {
    case SCE_KERNEL_ERROR_SEMA_ZERO: errno = EAGAIN; break;
    case SCE_KERNEL_ERROR_SEMA_OVF: errno = EOVERFLOW; break;
    case SCE_KERNEL_ERROR_WAIT_TIMEOUT: errno = ETIMEDOUT; break;
    case SCE_KERNEL_ERROR_WAIT_CANCEL: errno = EINTR; break;
    default: errno = EINVAL; break;
    }
    return -1;
}

int __wrap_sem_init(sem_t *sem, int shared, unsigned int value)
{
    if (shared || value > INT_MAX) {
        errno = shared ? ENOSYS : EINVAL;
        return -1;
    }
    SceUID id = sceKernelCreateSema("mono-semaphore", 0, value, INT_MAX, NULL);
    if (id < 0) {
        errno = ENOSPC;
        return -1;
    }
    *sem = (sem_t)(intptr_t)id;
    return 0;
}

int __wrap_sem_destroy(sem_t *sem)
{
    int result = sem_result(sceKernelDeleteSema(sem_id(sem)));
    if (!result)
        *sem = NULL;
    return result;
}

int __wrap_sem_trywait(sem_t *sem)
{
    return sem_result(sceKernelPollSema(sem_id(sem), 1));
}

int __wrap_sem_wait(sem_t *sem)
{
    return sem_result(sceKernelWaitSema(sem_id(sem), 1, NULL));
}

int __wrap_sem_timedwait(sem_t *sem, const struct timespec *deadline)
{
    if (!deadline)
        return __wrap_sem_wait(sem);
    if (__wrap_sem_trywait(sem) == 0)
        return 0;
    if (errno != EAGAIN)
        return -1;
    if (deadline->tv_nsec < 0 || deadline->tv_nsec >= 1000000000) {
        errno = EINVAL;
        return -1;
    }
    for (;;) {
        struct timespec now;
        if (clock_gettime(CLOCK_REALTIME, &now) < 0)
            return -1;
        int64_t remaining = ((int64_t)deadline->tv_sec - now.tv_sec) * 1000000
            + (deadline->tv_nsec - now.tv_nsec + 999) / 1000;
        if (remaining <= 0) {
            errno = ETIMEDOUT;
            return -1;
        }
        SceUInt delay = remaining > UINT32_MAX ? UINT32_MAX : (SceUInt)remaining;
        int result = sceKernelWaitSema(sem_id(sem), 1, &delay);
        if (result != SCE_KERNEL_ERROR_WAIT_TIMEOUT || remaining <= UINT32_MAX)
            return sem_result(result);
    }
}

int __wrap_sem_post_multiple(sem_t *sem, int count)
{
    return sem_result(sceKernelSignalSema(sem_id(sem), count));
}

int __wrap_sem_post(sem_t *sem)
{
    return __wrap_sem_post_multiple(sem, 1);
}
