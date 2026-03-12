#include "dmalloc.h"
#include <cstdio>
#include <cstring>
// Trivial check: no allocations == zero statistics.

// we just copied test001.cc as an example!

int main() {
    // Allocate 10 bytes, write "hello" into it
    char *p = (char*) dmalloc(10, __FILE__, __LINE__);
    strcpy(p, "hello");

    // Grow the allocation to 20 bytes and append " world"
    p = (char*) drealloc(p, 20, __FILE__, __LINE__);
    strcat(p, " world");

    // Print the final string.  Expected: "hello world"
    printf("%s\n", p);

    // Free the memory and print statistics
    dfree(p, __FILE__, __LINE__);
    print_statistics();
    return 0;
}

// Lines starting with "//!" define the expected output for this test.
//! hello world
//! alloc count: active          0   total          2   fail          0
//! alloc size:  active          0   total          30   fail          0
