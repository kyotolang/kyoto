#pragma once

#include <stdint.h>
#include <stddef.h>

// The runtime owns the stop-the-world protocol and enumerates conservative
// roots. Candidates may be integers or interior pointers. Objects must stay
// at stable addresses. The visitor is valid only during collect().
typedef void (*gc_visit_fn)(uintptr_t candidate);
typedef void (*gc_roots_fn)(gc_visit_fn visit);

struct gc_backend
{
    // Runs without the scheduler lock, possibly on several workers at once.
    // Return an unpublished allocation or NULL on failure. It must survive
    // a collection before publish() and must never already be in the heap.
    void *(*prepare)(size_t bytes);

    // The runtime serializes these operations. They may not park or reenter
    // the runtime. publish() returns the zeroed, word-aligned payload.
    int (*should_collect)(size_t bytes);
    void *(*publish)(void *allocation);
    size_t (*collect)(gc_roots_fn roots); // Number of reclaimed objects.
};

// Zero-filled pages. The size passed to unmap_pages must match the request.
static void *map_pages(size_t bytes);
static void unmap_pages(void *base, size_t bytes);
// The selected file defines static const struct gc_backend collector_backend.
