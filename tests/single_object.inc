// Test backend for gc_global_root_test.c. The test needs just one allocation.
static uintptr_t slot[4];
static int occupied, reachable;

static void *reserve_slot(size_t bytes)
{
    return bytes <= sizeof(slot) && !occupied ? slot : NULL;
}

static int never_collect_automatically(size_t bytes)
{
    (void)bytes;
    return 0;
}

static void *publish_slot(void *allocation)
{
    occupied = 1;
    return allocation;
}

static void check_root(uintptr_t candidate)
{
    if (candidate - (uintptr_t)slot < sizeof(slot))
        reachable = 1;
}

static size_t collect_slot(gc_roots_fn roots)
{
    reachable = 0;
    roots(check_root);
    if (!occupied || reachable)
        return 0;
    for (size_t i = 0; i < sizeof(slot) / sizeof(*slot); i++)
        slot[i] = 0;
    occupied = 0;
    return 1;
}

static const struct gc_backend collector_backend = {
    .prepare = reserve_slot,
    .should_collect = never_collect_automatically,
    .publish = publish_slot,
    .collect = collect_slot,
};
