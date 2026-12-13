#include "status_shm.h"

#include <fcntl.h>
#include <stddef.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define SNAPSHOT_TRIES 1000

static void *shm_map(const char *name, size_t size, int writer)
{
    int fd = writer ? shm_open(name, O_RDWR | O_CREAT, 0644) : shm_open(name, O_RDONLY, 0);
    if (fd < 0) {
        return NULL;
    }
    if (writer && ftruncate(fd, (off_t)size) != 0) {
        close(fd);
        return NULL;
    }
    void *p = mmap(NULL, size, writer ? PROT_READ | PROT_WRITE : PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    return p == MAP_FAILED ? NULL : p;
}

/* Seqlock writer: gen is odd while the body is being copied. The body is
 * everything after the 4-byte gen field. */
static void seq_write(uint32_t *gen, void *dst, const void *src, size_t size)
{
    uint32_t g = __atomic_load_n(gen, __ATOMIC_RELAXED);
    __atomic_store_n(gen, g + 1, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    memcpy((char *)dst + sizeof(uint32_t), (const char *)src + sizeof(uint32_t),
           size - sizeof(uint32_t));
    __atomic_store_n(gen, g + 2, __ATOMIC_RELEASE);
}

static int seq_read(const uint32_t *gen, void *dst, const void *src, size_t size)
{
    for (int i = 0; i < SNAPSHOT_TRIES; i++) {
        uint32_t g1 = __atomic_load_n(gen, __ATOMIC_ACQUIRE);
        if (g1 & 1u) {
            continue;
        }
        memcpy(dst, src, size);
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(gen, __ATOMIC_RELAXED) == g1) {
            *(uint32_t *)dst = g1;
            return 0;
        }
    }
    return -1;
}

int status_shm_create(atp_status_t **out)
{
    *out = shm_map(STATUS_SHM_NAME, sizeof(atp_status_t), 1);
    return *out != NULL ? 0 : -1;
}

int status_shm_open_ro(const atp_status_t **out)
{
    *out = shm_map(STATUS_SHM_NAME, sizeof(atp_status_t), 0);
    return *out != NULL ? 0 : -1;
}

int sim_shm_create(sim_status_t **out)
{
    *out = shm_map(SIM_SHM_NAME, sizeof(sim_status_t), 1);
    return *out != NULL ? 0 : -1;
}

int sim_shm_open_ro(const sim_status_t **out)
{
    *out = shm_map(SIM_SHM_NAME, sizeof(sim_status_t), 0);
    return *out != NULL ? 0 : -1;
}

void status_publish(atp_status_t *s, const atp_status_t *src)
{
    seq_write(&s->gen, s, src, sizeof(*s));
}

void sim_publish(sim_status_t *s, const sim_status_t *src)
{
    seq_write(&s->gen, s, src, sizeof(*s));
}

int status_snapshot(const atp_status_t *s, atp_status_t *dst)
{
    return seq_read(&s->gen, dst, s, sizeof(*s));
}

int sim_snapshot(const sim_status_t *s, sim_status_t *dst)
{
    return seq_read(&s->gen, dst, s, sizeof(*s));
}

int launcher_shm_create(launcher_status_t **out)
{
    *out = shm_map(LAUNCHER_SHM_NAME, sizeof(launcher_status_t), 1);
    return *out != NULL ? 0 : -1;
}

int launcher_shm_open_ro(const launcher_status_t **out)
{
    *out = shm_map(LAUNCHER_SHM_NAME, sizeof(launcher_status_t), 0);
    return *out != NULL ? 0 : -1;
}

void launcher_publish(launcher_status_t *s, const launcher_status_t *src)
{
    seq_write(&s->gen, s, src, sizeof(*s));
}

int launcher_snapshot(const launcher_status_t *s, launcher_status_t *dst)
{
    return seq_read(&s->gen, dst, s, sizeof(*s));
}
