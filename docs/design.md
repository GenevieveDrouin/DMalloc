# Design Document — Assignment 3: DMalloc  
**Author:** Genevieve Drouin  
**Date:** October 24, 2025  

---

## 1. Step-by-Step Plan / Order of Implementation  

### **Stage 1 — Statistics Tracking (`get_statistics`, `print_statistics`)**
- Define a **global `dmalloc_stats` structure** (already declared in `dmalloc.h`) to track:
  - `nactive`, `active_size`, `ntotal`, `total_size`, `nfail`, `fail_size`, `heap_min`, `heap_max`
- Maintain these fields on every allocation and free.  
  - On successful allocation: increment `nactive`, `ntotal`, `active_size`, `total_size`.  
  - On successful free: decrement `nactive` and `active_size`.  
- Initialize `heap_min` and `heap_max` to track the smallest and largest allocated addresses.
- Implement `get_statistics()` to copy the global stats into the user-provided struct, and `print_statistics()` to display them as in `test001.cc`.

---

### **Stage 2 — Allocation Bookkeeping and Metadata**
- Use a **global table or array** to record each active allocation:
  - Store `ptr`, `size`, and optionally `file`/`line`.  
  - Update the table whenever `dmalloc` or `dfree` is called.
- For memory bookkeeping, use plain C arrays or a linked list — no STL containers are allowed.  
  - Each record allows `dfree()` to confirm whether a pointer was actually allocated.

---

### **Stage 3 — Invalid Free Detection**
- In `dfree()`:
  - If `ptr == NULL`, do nothing.  
  - Search the allocation table.  
  - If `ptr` is not found → print  
    ```
    MEMORY BUG???: invalid free of pointer <addr>, not allocated
    <file>:<line>
    ```
    and abort.  
  - If `ptr` was already freed → print a similar error for a double free and abort.
- Implement formatted diagnostics matching the expected output in the provided tests.

---

### **Stage 4 — Leak Reporting (`print_leak_report`)**
- When the program terminates or explicitly calls `print_leak_report()`, iterate over all entries still marked “active.”
- Print each remaining allocation in the format:
    `LEAK CHECK: <pointer> <size> bytes`

---

### **Stage 5 — Integer Overflow Protection**
- Before calling `base_malloc()` or `base_free()`, verify that:
- `sz + metadata_size` does not overflow `size_t`.  
- For `dcalloc()`, `nmemb * sz` is checked with `__builtin_mul_overflow()`.  
- On failure:
- Increment `nfail` and `fail_size`.  
- Return `NULL`.

---

### **Stage 6 — `calloc` Implementation**
- Implement `dcalloc(nmemb, sz, file, line)` to:
    - Verify overflow.
    - Call `dmalloc(nmemb * sz)` if safe.
    - Initialize the allocated block to zero with `memset`.

---

## 3. Data Structures and Functions  

### **Core Structures**
```c
typedef struct {
  void*      ptr;     // allocated pointer
  size_t     size;    // allocation size
  const char* file;   // source filename
  long       line;    // source line
  bool       active;  // currently active?
} allocation_record;
```

Maintain a global array `allocations[]` (or linked list) of active records.  
Use `dmalloc_stats global_stats` for global counters to track allocation totals and heap boundaries.

---

### **Functions to Implement**

| **Function** | **Purpose** |
|:--|:--|
| `void* dmalloc(size_t sz, const char* file, long line)` | Allocate memory via `base_malloc()`, record metadata, and update stats. |
| `void dfree(void* ptr, const char* file, long line)` | Validate pointer; handle invalid/double frees; update stats; call `base_free()`. |
| `void* dcalloc(size_t nmemb, size_t sz, const char* file, long line)` | Check overflow, allocate, and zero-fill memory. |
| `void get_statistics(dmalloc_stats* stats)` | Copy global statistics into the provided struct. |
| `void print_statistics(void)` | Print allocation statistics exactly as in the given tests. |
| `void print_leak_report(void)` | Report all still-active allocations when called. |

---

## 4. Anticipated Challenges and Research Areas  

| **Challenge** | **Research Plan** |
|:--|:--|
| Correctly tracking `heap_min` and `heap_max` | Compare pointer addresses on each allocation to update min/max values. |
| Efficient bookkeeping in C (no STL) | Implement a simple resizable array or linked list to store allocation records. |
| Overflow detection | Use `__builtin_mul_overflow` for `dcalloc` and manual overflow checks for `dmalloc`. |
| Accurate error formatting | Match the tests’ stderr output exactly using `fprintf(stderr, ...)`. |
| Synchronization with base allocator | Use `base_allocator_disable()` to temporarily suspend DMalloc logic during internal operations. |

---

## 5. Expected Difficulties  

- Detecting double frees versus wild pointers precisely.  
- Avoiding false positives in `heap_min`/`heap_max` tracking.  
- Implementing a resizable bookkeeping structure without introducing new leaks.  
- Maintaining byte-for-byte matching output for all test cases.  

---

## 6. Summary  

This design implements a **debugging memory allocator** that wraps the base allocator with metadata tracking, diagnostics, and reporting.  

The implementation proceeds incrementally through:  
1. Statistics tracking  
2. Bookkeeping  
3. Invalid free detection  
4. Leak reporting  
5. Overflow checks  
6. `calloc` support  