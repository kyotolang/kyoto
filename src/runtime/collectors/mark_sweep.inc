// Non-moving conservative collector. Each object owns its page mapping.
struct object
{
    struct object *next;
    size_t size;
    uintptr_t marked;
    unsigned char data[];
};

static struct object *objects;
static size_t allocation_requests;

// Conservative scans visit every word of source buffers. Discard words
// outside the current heap before looking up a possible interior pointer.
static uintptr_t heap_low, heap_high;

static void mark(uintptr_t candidate)
{
    if (candidate < heap_low || candidate >= heap_high)
        return;
    for (struct object *item = objects; item; item = item->next)
    {
        uintptr_t begin = (uintptr_t)item->data;
        if (candidate < begin || candidate - begin >= item->size)
            continue;
        if (item->marked)
            return;
        item->marked = 1;
        for (size_t offset = 0; offset + sizeof(uintptr_t) <= item->size; offset += sizeof(uintptr_t))
            mark(*(uintptr_t *)(item->data + offset));
        return;
    }
}

static void *prepare_object(size_t size)
{
    if (size > (size_t)-1 - offsetof(struct object, data))
        return NULL;
    struct object *item = map_pages(offsetof(struct object, data) + size);
    if (item)
    {
        item->size = size;
        item->marked = 0;
    }
    return item;
}

static void *publish_object(void *allocation)
{
    struct object *item = allocation;
    item->next = objects;
    objects = item;
    return item->data;
}

static int should_collect(size_t bytes)
{
    (void)bytes;
    return ++allocation_requests >= 64;
}

static size_t mark_sweep(gc_roots_fn enumerate)
{
    size_t freed = 0;
    allocation_requests = 0;
    heap_low = UINTPTR_MAX;
    heap_high = 0;
    for (struct object *item = objects; item; item = item->next)
    {
        uintptr_t begin = (uintptr_t)item->data;
        if (begin < heap_low)
            heap_low = begin;
        if (begin + item->size > heap_high)
            heap_high = begin + item->size;
    }
    enumerate(mark);

    struct object **link = &objects;
    while (*link)
    {
        struct object *item = *link;
        if (item->marked)
        {
            item->marked = 0;
            link = &item->next;
        }
        else
        {
            *link = item->next;
            freed++;
            unmap_pages(item, offsetof(struct object, data) + item->size);
        }
    }
    return freed;
}

static const struct gc_backend collector_backend = {
    .prepare = prepare_object,
    .publish = publish_object,
    .should_collect = should_collect,
    .collect = mark_sweep,
};
