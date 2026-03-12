# Extra Credit — Debugging Memory Allocator

## Reallocation (`drealloc`)

The extra‑credit portion of the assignment required us to implement a
`drealloc` function, analogous to the C standard library’s `realloc`.  The
function should reallocate a block of memory while preserving its contents and
updating the allocator’s internal bookkeeping.  We implemented `drealloc` in
`dmalloc.c` with the following behaviour:

- **`ptr == NULL`** – When a `NULL` pointer is passed, `drealloc` simply
  delegates to `dmalloc` and returns a newly allocated block of the requested
  size.  This mirrors the standard `realloc` semantics.
- **`sz == 0`** – When the requested size is zero, `drealloc` delegates to
  `dfree` and returns `NULL`.  The block is freed and the allocator’s
  statistics are updated accordingly.
- **Valid pointer and non‑zero size** – The function locates the header
  associated with the existing allocation and verifies that it has not been
  freed and that its canary values are intact.  If these checks fail,
  `drealloc` prints a `MEMORY BUG` message and aborts.  Otherwise, a new
  block is allocated via `dmalloc(sz, file, line)`.  We then copy
  `min(sz, old_size)` bytes from the old block to the new block using
  `memcpy`, free the old block with `dfree`, and return a pointer to the
  new block.

This implementation ensures that reallocation correctly handles edge cases
(`NULL` pointer, zero size) and updates the global statistics and shadow
table.

## Sanitizer Research

Modern debugging memory allocators are deeply integrated with the compiler and
runtime, providing efficient detection of memory errors such as use‑after‑free
and buffer overflows.  A widely used example is **AddressSanitizer (ASan)**,
available in LLVM/Clang and GCC.  ASan works by instrumenting the compiled
code and maintaining *shadow memory* to detect invalid memory accesses at
runtime.  According to the Clang documentation, AddressSanitizer consists of
a **compiler instrumentation module** and a **run‑time library** and is
capable of detecting out‑of‑bounds accesses to heap, stack and global
objects, use‑after‑free, use‑after‑return, use‑after‑scope, double/invalid
frees and even memory leaks:contentReference[oaicite:0]{index=0}.  When compiled with
`-fsanitize=address`, ASan inserts checks around memory accesses, and if a
violation is detected it prints a detailed error message (including a stack
trace) before terminating the program:contentReference[oaicite:1]{index=1}.  The typical
performance overhead is about 2×:contentReference[oaicite:2]{index=2}, but this trade‑off
is often acceptable during development because the tool can discover bugs
that would otherwise be missed.

To use ASan in practice, you compile and link your program with
`-fsanitize=address` and optionally disable optimizations that interfere with
stack traces (e.g. `-fno‑omit‑frame‑pointer`):contentReference[oaicite:3]{index=3}.  The
resulting executable links against the ASan runtime library.  At runtime,
memory accesses are checked against the shadow memory and, if an invalid
access occurs, ASan reports the precise location of the error.  Although
ASan introduces overhead and terminates on the first error, it provides
highly accurate detection with few false positives.  For more details, see
the AddressSanitizer documentation:contentReference[oaicite:4]{index=4}. 
https://clang.llvm.org/docs/AddressSanitizer.html
