KYOTO_ABI struct kyoto_string *kyoto_describe(uintptr_t identity, const struct kyoto_string *name)
{
    static const char digits[] = "0123456789abcdef";
    uint32_t hash = (uint32_t)(identity ^ (identity >> 32));
    hash ^= hash >> 16;
    hash *= UINT32_C(0x7feb352d);
    hash ^= hash >> 15;
    char hex[8];
    unsigned int count = 0;
    do
    {
        hex[count++] = digits[hash & 15];
        hash >>= 4;
    } while (hash);

    struct kyoto_string *description = gc_alloc(sizeof(*description) + name->size + 1 + count);
    char *bytes = (char *)(description + 1);
    for (int64_t i = 0; i < name->size; i++)
        bytes[i] = name->data[i];
    bytes[name->size] = '@';
    for (unsigned int i = 0; i < count; i++)
        bytes[name->size + 1 + i] = hex[count - 1 - i];
    description->data = bytes;
    description->size = name->size + 1 + count;
    return description;
}
