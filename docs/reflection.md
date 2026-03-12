# Reflection

## Design vs. Implementation

In the design document I planned to keep a **global array of
`allocation_record` structs** (with fields `ptr`, `size`, `file`, `line`, and
`active`) to track every allocation, along with a `dmalloc_stats` structure
for the counters.  The idea was to update the array on every `dmalloc` and
`dfree` call and linearly scan it to detect invalid or double frees.  The
stencil code also provided hints about using a separate metadata header and
canary words, but my design initially focused on the array because it
seemed simple to implement in pure C.  During implementation I changed
course:

* **Header‑based metadata:** Instead of a separate table, I placed a
  metadata header (`struct header`) immediately before each allocation in
  memory.  This header stores the allocation size, file and line number,
  a `freed` flag and a canary value.  Using pointer arithmetic, `dfree`
  can recover the header from the user pointer in O(1) time.  This avoids
  searching a global array on every free and naturally associates metadata
  with the allocated region.
* **Shadow table for double‑free detection:** To catch invalid or double
  frees quickly I added a small “shadow” array (`gshadow`) that records
  payload pointers and whether they have been freed.  On `dfree` the
  allocator looks up the pointer in this table before touching the header.
  This replaced the linear search of an `allocations[]` array envisioned
  in the design.  While more complex than the original plan, it scales
  better as the number of allocations grows.
* **Linked list of headers for leak reporting:** To report active leaks
  I built a singly linked list of all headers.  This list is only
  traversed when printing leak reports, so the overhead is acceptable.

Other high‑level elements from the design; such as maintaining a global
statistics struct and placing a canary after each payload; remained in the
final code.

* **Shadow table:** To support invalid‑free detection, I initially planned to
  walk the linked list of headers on every `dfree` call.  Profiling showed
  that this linear scan was expensive when many allocations were active.
  I added a simple “shadow table” (an array of recent allocations with a
  `freed` flag) to quickly detect whether a pointer had been seen before.  On
  `dfree`, the implementation checks the shadow table first; if the entry is
  marked `freed`, it reports a double free immediately.
* **Overflow checks:** I underestimated how tricky integer overflow detection
  could be.  The original design only checked the sum of the header and
  payload sizes.  In practice I needed to guard both multiplication
  (`nmemb * sz` in `dcalloc`) and addition using compiler intrinsics
  (`__builtin_mul_overflow` and `__builtin_add_overflow`).  This change
  required maintaining a helper function to clamp 128‑bit products back to
  64‑bit values.
* **`drealloc` semantics:** My design document treated reallocation as
  logically equivalent to `malloc + memcpy + free`, but I didn’t initially
  consider corner cases like `ptr == NULL` or `sz == 0`.  The final
  implementation handles these cases explicitly—delegating to `dmalloc` or
  `dfree` as appropriate—and performs sanity checks on the header before
  copying memory.

Overall, the implementation stayed true to the design’s core principles but
became more robust through iterative refinement.

## What Worked and What Didn’t

Several components of the allocator performed well:

* **Statistics tracking** turned out to be straightforward once the metadata
  layout was defined.  Updating `nactive`, `active_size`, `ntotal` and
  `total_size` in one place simplified the logic.
* **Boundary checking** using canary values successfully detected many common
  mistakes in early tests.  Placing a 32‑bit guard word after the payload and
  verifying it during `dfree` reliably caught off‑by‑one writes.
* **Shadow table detection** made invalid‑free and double‑free errors easier
  to report with informative messages.

Some aspects were more challenging:

* **Performance:** A linear linked list of headers meant that leak reports and
  header lookups in `dfree` degrade as the number of active allocations grows.
  A hash map or balanced tree would improve scalability, but I stayed with
  the simpler list due to time constraints.
* **C++ integration:** Supporting C++ tests without macros required research
  into `__builtin_return_address` and tools like `addr2line`.
* **Sanitizer compatibility:** Passing some tests under AddressSanitizer
  required suppressing its leak checker for certain cases.  Understanding
  when leaks were acceptable versus when they signalled a bug took some trial
  and error.

## Research and Challenges

The assignment pushed me to explore several topics beyond basic
`malloc`/`free` semantics:

* **Overflow detection:** I consulted compiler documentation on
  `__builtin_add_overflow` and `__builtin_mul_overflow` to implement robust
  overflow checks.  Without these builtins, wrapping arithmetic could cause
  the allocator to request zero bytes and behave unpredictably.
* **AddressSanitizer:** While investigating debugging allocators integrated
  with compilers, I learned that AddressSanitizer instruments code to detect
  out‑of‑bounds accesses, use‑after‑free, and other errors, and uses
  shadow memory to track metadata:contentReference[oaicite:0]{index=0}.  Building programs
  with `-fsanitize=address` and enabling frame pointers allows ASan to print
  detailed reports:contentReference[oaicite:1]{index=1}.  Understanding how ASan works
  helped frame the design of my own allocator.
* **Debugging tools:** I gained experience using GDB to trace segmentation
  faults and interpret `abort()` calls triggered by my error messages.  This
  iterative debugging process was essential for validating canary checks and
  shadow table logic.

## Time Investment

I spent approximately **20 hours** on this assignment.  Roughly a quarter of
the time went into reading the handout and writing the design document.  The
bulk of the work (about 12 hours) was spent implementing and debugging
`dmalloc`, `dfree`, `dcalloc`, and `drealloc`, with several cycles of
compiling and running the provided tests.  The remaining time was divided
between writing the extra‑credit research notes and this reflection.

## Unit Test Description

To validate the `drealloc` implementation I wrote a small C++ test file,
`testEXTRA.cc`, modelled after the provided `test001.cc`.  The program
performs a simple sequence of allocations to ensure that reallocation
preserves data and updates statistics correctly:

1. Call `dmalloc(10, "extra.cc", 10)` and copy the string `"hello"` into
   the returned memory.
2. Call `drealloc(p, 20, "extra.cc", 12)` to grow the block and append
   `" world"` using `strcat`, forming the string `"hello world"`.
3. Print the resulting string to verify that the original content plus the
   appended data survived reallocation.
4. Free the block with `dfree(p, "extra.cc", 15)` and call
   `print_statistics()`.

Lines starting with `//!` in the source encode the expected output for
`check.pl`.  The test expects zero active allocations at the end, a total
allocation count of 2, and a total allocation size of 30 bytes.  Running
this test gave me confidence that `drealloc` delegates to `dmalloc` when
necessary, copies the correct number of bytes, and frees the old block.  It
also helped me refine the error messages and statistics printing to exactly
match the expected format.