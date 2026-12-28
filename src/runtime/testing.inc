KYOTO_ABI int64_t kyoto_test_result(int64_t result, int64_t boolean)
{
    if (boolean)
    {
        if (result)
            return 0;
        panic_write("returned false (expected true)\n");
        return 1;
    }
    if (!result)
        return 0;

    char number[21];
    char *end = number + sizeof(number), *digit = end;
    uint64_t value = result < 0 ? 0 - (uint64_t)result : (uint64_t)result;
    do
    {
        *--digit = '0' + value % 10;
        value /= 10;
    } while (value);
    if (result < 0)
        *--digit = '-';
    panic_write("returned ");
    kyoto_io_write(2, digit, end - digit);
    panic_write(" (expected 0)\n");
    return 1;
}

KYOTO_ABI int64_t kyoto_test_index(void)
{
#ifdef _WIN32
    // The host appends the test number as the last argument.
    const uint16_t *command = GetCommandLineW(), *end = command;
    while (*end)
        end++;
    int quoted = end > command && end[-1] == '"';
    if (quoted)
        end--;
    const uint16_t *arg = end;
    while (arg > command && arg[-1] >= '0' && arg[-1] <= '9')
        arg--;
    if (arg - command <= quoted || (quoted && arg[-1] != '"') || arg[-1 - quoted] != ' ')
        return 0;
#else
    const uintptr_t *initial_stack = (const uintptr_t *)main_coroutine.stack_top;
    if (initial_stack[0] != 2)
        return 0;
    const char *arg = (const char *)initial_stack[2];
    const char *end = arg;
    while (*end)
        end++;
#endif
    int64_t index = 0;
    for (; arg < end; arg++)
    {
        if (*arg < '0' || *arg > '9' || index > 999999)
            return 0;
        index = index * 10 + *arg - '0';
    }
    return index;
}
