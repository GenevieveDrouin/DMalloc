//#define DMALLOC_DISABLE 1
#define DMALLOC_CANARY 0xDEADBEEF
#include "dmalloc.h"
#include <limits.h>
#include <stdbool.h>

typedef struct header {
    size_t size;
    const char *file;
    long line;
    int freed;
    uint32_t canary;
    struct header* next;
} header_t;

static dmalloc_stats gstats = {
    .nactive = 0, .active_size = 0, .ntotal = 0, .total_size = 0,
    .nfail = 0, .fail_size = 0, .heap_min = UINTPTR_MAX, .heap_max = 0
};

static header_t *head = NULL;

#define DMALLOC_MAX_RECORDS 100000
typedef struct {
    void *payload;
    header_t *hdr;
    int freed;
} dshadow_t;
static dshadow_t gshadow[DMALLOC_MAX_RECORDS];
static size_t gshadow_n = 0;

static inline bool add_overflow_size(size_t a, size_t b, size_t* out) {
    return __builtin_add_overflow(a, b, out);
}

static inline bool mul_overflow_size(size_t a, size_t b, size_t* out) {
    return __builtin_mul_overflow(a, b, out);
}

static inline unsigned long long mul_ull_clamped(size_t a, size_t b) {
    __uint128_t p = ( __uint128_t)(unsigned long long)a
                  * ( __uint128_t)(unsigned long long)b;
    if (p > ULLONG_MAX) return ULLONG_MAX;
    return (unsigned long long)p;
}

static inline bool in_heap(uintptr_t addr)
{
    return addr >= gstats.heap_min && addr < gstats.heap_max;
}

static header_t* find_owner(uintptr_t addr)
{
    header_t *hdr = (header_t*) (addr - sizeof(header_t));
    if (!hdr) return NULL;

    uintptr_t start = (uintptr_t)(hdr + 1);
    uintptr_t end   = start + hdr->size;
    if (!hdr->freed && addr > start && addr < end)
        return hdr;
    return NULL;
}

/**
 * dmalloc(sz,file,line)
 *      malloc() wrapper. Dynamically allocate the requested amount `sz` of memory and 
 *      return a pointer to it 
 * 
 * @arg size_t sz : the amount of memory requested 
 * @arg const char *file : a string containing the filename from which dmalloc was called 
 * @arg long line : the line number from which dmalloc was called 
 * 
 * @return a pointer to the heap where the memory was reserved
 */
void* dmalloc(size_t sz, const char* file, long line) {
    (void) file, (void) line;   // avoid uninitialized variable warnings
    // Your code here.
    size_t payload = (sz == 0 ? 1 : sz);

    size_t total = 0;
    if (add_overflow_size(sizeof(header_t) + sizeof(uint32_t), payload, &total)) {
        gstats.nfail++;
        gstats.fail_size += (unsigned long long) sz;
        return NULL;
    }

    header_t *hdr = (header_t *) base_malloc(total);
    if (!hdr) {
        gstats.nfail++;
        gstats.fail_size += (unsigned long long) sz;
        return NULL;
    }

    hdr->size  = payload;
    hdr->file  = file;
    hdr->line  = line;
    hdr->freed = 0;
    hdr->canary = DMALLOC_CANARY;

    uintptr_t end_guard = (uintptr_t)(hdr + 1) + payload;
    memcpy((void *) end_guard, &hdr->canary, sizeof(uint32_t));

    hdr->next = head;
    head = hdr;

    gstats.nactive++;
    gstats.active_size += payload;
    gstats.ntotal++;
    gstats.total_size += payload;

    uintptr_t user_start = (uintptr_t)(hdr + 1);
    uintptr_t user_end   = user_start + payload + sizeof(uint32_t);
    if (user_start < gstats.heap_min)
        gstats.heap_min = user_start;
    if (user_end > gstats.heap_max)
        gstats.heap_max = user_end;

    void *user = (void *)(hdr + 1);

    // --- Shadow record (reuse freed slots)
    bool added = false;
    for (size_t i = 0; i < gshadow_n; i++) {
        if (gshadow[i].freed) {
            gshadow[i].payload = user;
            gshadow[i].hdr = hdr;
            gshadow[i].freed = 0;
            added = true;
            break;
        }
    }
    if (!added && gshadow_n < DMALLOC_MAX_RECORDS) {
        gshadow[gshadow_n].payload = user;
        gshadow[gshadow_n].hdr = hdr;
        gshadow[gshadow_n].freed = 0;
        gshadow_n++;
    }

    return user;
}

/**
 * dfree(ptr, file, line)
 *      free() wrapper. Release the block of heap memory pointed to by `ptr`. This should 
 *      be a pointer that was previously allocated on the heap. If `ptr` is a nullptr do nothing. 
 * 
 * @arg void *ptr : a pointer to the heap 
 * @arg const char *file : a string containing the filename from which dfree was called 
 * @arg long line : the line number from which dfree was called 
 */
void dfree(void* ptr, const char* file, long line) {
    (void) file, (void) line;   // avoid uninitialized variable warnings
    // Your code here.
    if (!ptr) return;

    uintptr_t addr = (uintptr_t)ptr;

    // 1️⃣ range check
    if (addr < gstats.heap_min || addr >= gstats.heap_max) {
        fprintf(stderr,
                "MEMORY BUG: %s:%ld: invalid free of pointer %p, not in heap\n",
                file, line, ptr);
        abort();
    }

    // 2️⃣ shadow table truth
    ssize_t sidx = -1;
    for (size_t i = 0; i < gshadow_n; i++) {
        if (gshadow[i].payload == ptr) { sidx = (ssize_t)i; break; }
    }

    if (sidx == -1) {
        // never allocated by us
        fprintf(stderr,
                "MEMORY BUG: %s:%ld: invalid free of pointer %p, not allocated\n",
                file, line, ptr);

        for (header_t *h = head; h; h = h->next) {
            if (!h->freed) {
                uintptr_t start = (uintptr_t)(h + 1);
                uintptr_t end   = start + h->size;
                if (addr > start && addr < end) {
                    size_t off = (size_t)(addr - start);
                    fprintf(stderr,
                            "%s:%ld: %p is %zu bytes inside a %zu byte region allocated here\n",
                            h->file, h->line, ptr, off, h->size);
                    break;
                }
            }
        }
        abort();
    }

    if (gshadow[sidx].freed) {
        // double free caught here — cannot be undone by memcpy
        fprintf(stderr,
                "MEMORY BUG: %s:%ld: invalid free of pointer %p, double free\n",
                file, line, ptr);
        abort();
    }

    gshadow[sidx].freed = 1;

    // 3️⃣ normal header lookup (best effort)
    header_t *hdr = head;
    while (hdr) {
        uintptr_t payload = (uintptr_t)(hdr + 1);
        if (payload == addr) break;

        header_t *nxt = hdr->next;
        if (nxt) {
            uintptr_t nxt_payload = (uintptr_t)(nxt + 1);
            if (nxt_payload < gstats.heap_min || nxt_payload >= gstats.heap_max) {
                hdr = NULL;
                break;
            }
        }
        hdr = hdr->next;
    }

    if (!hdr) {
        fprintf(stderr,
                "MEMORY BUG: %s:%ld: detected wild write during free of pointer %p\n",
                file, line, ptr);
        abort();
    }

    // 4️⃣ wild write check (front & tail canaries)
    uint32_t tail_val = 0;
    memcpy(&tail_val, (void*)((uintptr_t)(hdr + 1) + hdr->size), sizeof(uint32_t));
    if (hdr->canary != DMALLOC_CANARY || tail_val != DMALLOC_CANARY) {
        fprintf(stderr,
                "MEMORY BUG: %s:%ld: detected wild write during free of pointer %p\n",
                file, line, ptr);
        abort();
    }

    // 5️⃣ normal free bookkeeping
    hdr->freed = 1;
    gstats.nactive--;
    gstats.active_size -= hdr->size;

    base_free(hdr);
}

/**
 * dcalloc(nmemb, sz, file, line)
 *      calloc() wrapper. Dynamically allocate enough memory to store an array of `nmemb` 
 *      number of elements with wach element being `sz` bytes. The memory should be initialized 
 *      to zero  
 * 
 * @arg size_t nmemb : the number of items that space is requested for
 * @arg size_t sz : the size in bytes of the items that space is requested for
 * @arg const char *file : a string containing the filename from which dcalloc was called 
 * @arg long line : the line number from which dcalloc was called 
 * 
 * @return a pointer to the heap where the memory was reserved
 */
void* dcalloc(size_t nmemb, size_t sz, const char* file, long line) {
    // Your code here (to fix test014).
    size_t payload = 0;
    if (mul_overflow_size(nmemb, sz, &payload)) {
        gstats.nfail++;
        gstats.fail_size += mul_ull_clamped(nmemb, sz);
        return NULL;
    }
    if (payload == 0)
        payload = 1;

    size_t total = 0;
    if (add_overflow_size(sizeof(header_t) + sizeof(uint32_t), payload, &total)) {
        gstats.nfail++;
        gstats.fail_size += mul_ull_clamped(nmemb, sz);
        return NULL;
    }

    header_t *hdr = (header_t *) base_malloc(total);
    if (!hdr) {
        gstats.nfail++;
        gstats.fail_size += mul_ull_clamped(nmemb, sz);
        return NULL;
    }

    hdr->size = payload;
    hdr->file = file;
    hdr->line = line;
    hdr->freed = 0;
    hdr->canary = DMALLOC_CANARY;

    uintptr_t end_guard = (uintptr_t)(hdr + 1) + payload;
    memcpy((void *) end_guard, &hdr->canary, sizeof(uint32_t));

    hdr->next = head;
    head = hdr;

    gstats.nactive++;
    gstats.active_size += payload;
    gstats.ntotal++;
    gstats.total_size += payload;

    void *user = (void *)(hdr + 1);
    memset(user, 0, payload);

    uintptr_t user_start = (uintptr_t) user;
    uintptr_t user_end   = user_start + payload + sizeof(uint32_t);
    if (user_start < gstats.heap_min)
        gstats.heap_min = user_start;
    if (user_end > gstats.heap_max)
        gstats.heap_max = user_end;

    // Shadow record
    if (gshadow_n < DMALLOC_MAX_RECORDS) {
        gshadow[gshadow_n].payload = user;
        gshadow[gshadow_n].freed = 0;
        gshadow_n++;
    }

    return user;
}

/**
 * get_statistics(stats)
 *      fill a dmalloc_stats pointer with the current memory statistics  
 * 
 * @arg dmalloc_stats *stats : a pointer to the the dmalloc_stats struct we want to fill
 */
void get_statistics(dmalloc_stats* stats) {
    // Stub: set all statistics to enormous numbers
    //memset(stats, 255, sizeof(dmalloc_stats));
    // Your code here.
    if (stats) {
        *stats = gstats;
    }
}

/**
 * print_statistics()
 *      print the current memory statistics to stdout       
 */
void print_statistics() {
    dmalloc_stats stats;
    get_statistics(&stats);

    printf("alloc count: active %10llu   total %10llu   fail %10llu\n",
           stats.nactive, stats.ntotal, stats.nfail);
    printf("alloc size:  active %10llu   total %10llu   fail %10llu\n",
           stats.active_size, stats.total_size, stats.fail_size);
}

/**  
 * print_leak_report()
 *      Print a report of all currently-active allocated blocks of dynamic
 *      memory.
 */
void print_leak_report() {
    // Your code here.
    header_t *curr = head;
    while (curr) {
        if (!curr->freed) {
            fprintf(stdout,
                    "LEAK CHECK: %s:%ld: allocated object %p with size %zu\n",
                    curr->file, curr->line, (void *)(curr + 1), curr->size);
        }
        curr = curr->next;
    }
}

/**
 * drealloc(ptr, sz, file, line)
 *     Reallocate the dynamic memory pointed to by `ptr` to hold at least
 *     `sz` bytes, returning a pointer to the new block.
 *     If `ptr` is NULL, behaves like dmalloc(sz, file, line).
 *     If `sz` is 0, behaves like dfree(ptr, file, line).
 */
void* drealloc(void* ptr, size_t sz, const char* file, long line) {
    file = file ? file : "?:1";
    line = line ? line : 1;

    // Case 1: Equivalent to malloc
    if (ptr == NULL)
        return dmalloc(sz, file, line);

    // Case 2: Equivalent to free
    if (sz == 0) {
        dfree(ptr, file, line);
        return NULL;
    }

    // Locate existing header
    header_t *old_hdr = (header_t*)ptr - 1;
    if (old_hdr->freed || old_hdr->canary != DMALLOC_CANARY) {
        fprintf(stderr,
                "MEMORY BUG: %s:%ld: invalid realloc of pointer %p\n",
                file, line, ptr);
        abort();
    }

    size_t old_size = old_hdr->size;
    void *new_ptr = dmalloc(sz, file, line);
    if (!new_ptr)
        return NULL; // allocation failed

    // Copy old data into new block
    size_t copy_size = (sz < old_size) ? sz : old_size;
    memcpy(new_ptr, ptr, copy_size);

    // Free old block
    dfree(ptr, file, line);

    return new_ptr;
}