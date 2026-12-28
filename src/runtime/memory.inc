KYOTO_ABI void *gc_clone(const void *source, size_t size)
{
    unsigned char *copy = gc_alloc(size);
    const unsigned char *bytes = source;
    for (size_t i = 0; i < size; i++)
        copy[i] = bytes[i];
    return copy;
}

KYOTO_ABI void *gc_alloc_items(int64_t count, size_t item_size)
{
    if (count < 0 || (uint64_t)count > SIZE_MAX / item_size)
        out_of_memory();
    return gc_alloc((size_t)count * item_size);
}

KYOTO_ABI void *kyoto_memmove(void *destination, const void *source, size_t count)
{
    void *result = destination;
    if (!count || destination == source)
        return result;

    uintptr_t dst = (uintptr_t)destination, src = (uintptr_t)source;
    if (dst > src && dst - src < count)
    {
        dst += count - 1;
        src += count - 1;
        __asm__ volatile("std\n\trep movsb\n\tcld" : "+D"(dst), "+S"(src), "+c"(count) : : "memory", "cc");
    }
    else
        __asm__ volatile("rep movsb" : "+D"(dst), "+S"(src), "+c"(count) : : "memory");
    return result;
}

KYOTO_ABI void *kyoto_memzero(void *destination, size_t count)
{
    void *result = destination;
    __asm__ volatile("rep stosb" : "+D"(destination), "+c"(count) : "a"(0) : "memory");
    return result;
}

KYOTO_ABI void *gc_union_new(int64_t tag, uintptr_t payload)
{
    uintptr_t *value = gc_alloc(2 * sizeof(uintptr_t));
    value[0] = (uintptr_t)tag;
    value[1] = payload;
    return value;
}

KYOTO_ABI uintptr_t gc_union_get(const void *value, int64_t tag)
{
    if (!value || ((const uintptr_t *)value)[0] != (uintptr_t)tag)
        invalid_union();
    return ((const uintptr_t *)value)[1];
}
