//go:build esp32c6 || esp32c5

/* Port of ESP-IDF v6.1 components/bt/porting/mem/os_mempool.c, which libble_app.a
 * now needs. The NimBLE host is off, so there is no guard, poison or runtime allocation. */

#include <stdint.h>
#include <stddef.h>

#define OS_OK              0
#define OS_INVALID_PARM    3
#define OS_MEM_NOT_ALIGNED 4
#define OS_ALIGNMENT       4

#define OS_MEMPOOL_F_EXT         (1u << 0)
#define OS_MEMPOOL_F_FRAG        (1u << 3)
#define OS_MEMPOOL_F_COMBINATION (1u << 7)

struct os_memblock {
    struct os_memblock *next;
};

/* Layout from ESP-IDF components/bt/porting/include/os/os_mempool.h. */
struct os_mempool {
    uint32_t mp_block_size;
    uint16_t mp_num_blocks;
    uint16_t mp_num_free;
    uint16_t mp_min_free;
    uint8_t mp_flags;
    uint32_t mp_membuf_addr;
    struct os_mempool *mp_next;
    struct os_memblock *mp_first;
    const char *name;
};

struct os_mempool_ext;
typedef int os_mempool_put_fn(struct os_mempool_ext *mpe, void *data, void *arg);
typedef void *os_mempool_get_fn(struct os_mempool_ext *mpe, void *arg);

struct os_mempool_ext {
    struct os_mempool mpe_mp;
    os_mempool_put_fn *mpe_put_cb;
    void *mpe_put_arg;
    os_mempool_get_fn *mpe_get_cb;
    void *mpe_get_arg;
};

_Static_assert(sizeof(struct os_mempool) == 28, "os_mempool layout");

static struct os_mempool *s_mempool_list;

static uint32_t mempool_enter_critical(void) {
    uint32_t mstatus;
    __asm__ volatile ("csrrci %0, mstatus, 8" : "=r"(mstatus) :: "memory");
    return mstatus & 8u;
}

static void mempool_exit_critical(uint32_t mie) {
    if (mie) {
        __asm__ volatile ("csrsi mstatus, 8" ::: "memory");
    }
}

static uint32_t true_block_size(const struct os_mempool *mp) {
    return (mp->mp_block_size + OS_ALIGNMENT - 1) & ~(uint32_t)(OS_ALIGNMENT - 1);
}

static void chain_blocks(struct os_mempool *mp) {
    uint8_t *addr = (uint8_t *)(uintptr_t)mp->mp_membuf_addr;
    mp->mp_first = (struct os_memblock *)addr;
    if (mp->mp_num_blocks == 0) {
        return;
    }
    uint32_t size = true_block_size(mp);
    struct os_memblock *block = (struct os_memblock *)addr;
    for (uint16_t i = 1; i < mp->mp_num_blocks; i++) {
        addr += size;
        block->next = (struct os_memblock *)addr;
        block = block->next;
    }
    block->next = NULL;
}

int os_mempool_unregister(struct os_mempool *mp) {
    struct os_mempool **link = &s_mempool_list;
    while (*link != NULL) {
        if (*link == mp) {
            *link = mp->mp_next;
            mp->mp_next = NULL;
            return OS_OK;
        }
        link = &(*link)->mp_next;
    }
    return OS_INVALID_PARM;
}

static int mempool_init(struct os_mempool *mp, uint16_t blocks, uint32_t block_size,
                        void *membuf, const char *name, uint8_t flags) {
    if (mp == NULL || block_size == 0 || (membuf == NULL && blocks != 0)) {
        return OS_INVALID_PARM;
    }
    if (((uintptr_t)membuf & (OS_ALIGNMENT - 1)) != 0) {
        return OS_MEM_NOT_ALIGNED;
    }
    mp->mp_block_size = block_size;
    mp->mp_num_free = blocks;
    mp->mp_min_free = blocks;
    mp->mp_flags = flags;
    mp->mp_num_blocks = blocks;
    mp->mp_membuf_addr = (uint32_t)(uintptr_t)membuf;
    mp->name = name;
    chain_blocks(mp);

    /* ESP-IDF compares the name pointer to find a pool that is set up again. */
    for (struct os_mempool *cur = s_mempool_list; cur != NULL; cur = cur->mp_next) {
        if (cur->name == name) {
            os_mempool_unregister(cur);
            break;
        }
    }
    struct os_mempool **link = &s_mempool_list;
    while (*link != NULL) {
        link = &(*link)->mp_next;
    }
    mp->mp_next = NULL;
    *link = mp;
    return OS_OK;
}

int os_mempool_init(struct os_mempool *mp, uint16_t blocks, uint32_t block_size,
                    void *membuf, const char *name) {
    return mempool_init(mp, blocks, block_size, membuf, name, 0);
}

int os_mempool_ext_init(struct os_mempool_ext *mpe, uint16_t blocks, uint32_t block_size,
                        void *membuf, const char *name) {
    int rc = mempool_init(&mpe->mpe_mp, blocks, block_size, membuf, name, OS_MEMPOOL_F_EXT);
    if (rc != OS_OK) {
        return rc;
    }
    mpe->mpe_put_cb = NULL;
    mpe->mpe_put_arg = NULL;
    mpe->mpe_get_cb = NULL;
    mpe->mpe_get_arg = NULL;
    return OS_OK;
}

void os_ext_mempool_register_cb(struct os_mempool_ext *mpe, void *put_cb, void *put_arg,
                                void *get_cb, void *get_arg) {
    mpe->mpe_put_cb = (os_mempool_put_fn *)put_cb;
    mpe->mpe_put_arg = put_arg;
    mpe->mpe_get_cb = (os_mempool_get_fn *)get_cb;
    mpe->mpe_get_arg = get_arg;
}

int os_mempool_clear(struct os_mempool *mp) {
    if (mp == NULL) {
        return OS_INVALID_PARM;
    }
    mp->mp_num_free = mp->mp_num_blocks;
    mp->mp_min_free = mp->mp_num_blocks;
    chain_blocks(mp);
    return OS_OK;
}

void os_mempool_flags_set(struct os_mempool *mp, uint8_t flags) {
    mp->mp_flags |= flags;
}

static int memblock_from(const struct os_mempool *mp, const void *block_addr) {
    uint32_t addr = (uint32_t)(uintptr_t)block_addr;
    uint32_t size = true_block_size(mp);
    uint32_t end = mp->mp_membuf_addr + mp->mp_num_blocks * size;
    if (addr < mp->mp_membuf_addr || addr >= end) {
        return 0;
    }
    if (!(mp->mp_flags & OS_MEMPOOL_F_COMBINATION) && ((addr - mp->mp_membuf_addr) % size) != 0) {
        return 0;
    }
    return 1;
}

void *os_memblock_get(struct os_mempool *mp) {
    if (mp == NULL) {
        return NULL;
    }
    if (mp->mp_flags & OS_MEMPOOL_F_EXT) {
        struct os_mempool_ext *mpe = (struct os_mempool_ext *)mp;
        if (mpe->mpe_get_cb != NULL) {
            return mpe->mpe_get_cb(mpe, mpe->mpe_get_arg);
        }
    }
    struct os_memblock *block = NULL;
    uint32_t cs = mempool_enter_critical();
    if (mp->mp_num_free) {
        block = mp->mp_first;
        mp->mp_first = block->next;
        mp->mp_num_free--;
        if (mp->mp_min_free > mp->mp_num_free) {
            mp->mp_min_free = mp->mp_num_free;
        }
    }
    mempool_exit_critical(cs);
    return block;
}

int os_memblock_put_from_cb(struct os_mempool *mp, void *block_addr) {
    if (!(mp->mp_flags & OS_MEMPOOL_F_FRAG) && !memblock_from(mp, block_addr)) {
        return OS_INVALID_PARM;
    }
    struct os_memblock *block = (struct os_memblock *)block_addr;
    uint32_t cs = mempool_enter_critical();
    for (struct os_memblock *cur = mp->mp_first; cur != NULL; cur = cur->next) {
        if (cur == block) {
            mempool_exit_critical(cs);
            return OS_INVALID_PARM;
        }
    }
    if (mp->mp_num_free >= mp->mp_num_blocks) {
        mempool_exit_critical(cs);
        return OS_INVALID_PARM;
    }
    block->next = mp->mp_first;
    mp->mp_first = block;
    mp->mp_num_free++;
    mempool_exit_critical(cs);
    return OS_OK;
}

int os_memblock_put(struct os_mempool *mp, void *block_addr) {
    if (mp == NULL || block_addr == NULL) {
        return OS_INVALID_PARM;
    }
    if (mp->mp_flags & OS_MEMPOOL_F_EXT) {
        struct os_mempool_ext *mpe = (struct os_mempool_ext *)mp;
        if (mpe->mpe_put_cb != NULL) {
            return mpe->mpe_put_cb(mpe, block_addr, mpe->mpe_put_arg);
        }
    }
    return os_memblock_put_from_cb(mp, block_addr);
}
