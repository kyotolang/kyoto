static int64_t write_bytes(int64_t stream, const void *data, int64_t length)
{
#ifdef _WIN32
    if ((stream != 1 && stream != 2) || length < 0)
        return -1;
    if (!length)
        return 0;
    unsigned long written;
    unsigned long count = length > UINT32_MAX ? UINT32_MAX : (unsigned long)length;
    void *handle = GetStdHandle(stream == 1 ? (unsigned long)-11 : (unsigned long)-12);
    return WriteFile(handle, data, count, &written, NULL) ? (int64_t)written : -1;
#else
    register long write_number __asm__("rax") = 1;
    __asm__ volatile("syscall" : "+a"(write_number) : "D"(stream), "S"(data), "d"(length)
                     : "rcx", "r11", "memory");
    return write_number;
#endif
}

KYOTO_ABI int64_t kyoto_io_read(int64_t stream, void *data, int64_t length)
{
    if (stream != 0 || length < 0)
        return -1;
    uintptr_t roots[6];
    save_thread_roots(roots);
    roots[5] = (uintptr_t)data;
    struct coroutine *task = current();
    block_thread(task, roots);
#ifdef _WIN32
    unsigned long received;
    unsigned long count = length > UINT32_MAX ? UINT32_MAX : (unsigned long)length;
    int success = ReadFile(GetStdHandle((unsigned long)-10), data, count, &received, NULL);
    int64_t result = success ? (int64_t)received : (GetLastError() == 109 ? 0 : -1); // ERROR_BROKEN_PIPE
#else
    long result;
    do
    {
        __asm__ volatile("syscall" : "=a"(result) : "0"(0L), "D"(stream), "S"(data), "d"(length)
                         : "rcx", "r11", "memory");
    } while (result == -4); // EINTR
#endif
    resume_thread(task);
    return result;
}

KYOTO_ABI int64_t kyoto_io_write(int64_t stream, const void *data, int64_t length)
{
    uintptr_t roots[6];
    save_thread_roots(roots);
    roots[5] = (uintptr_t)data;
    struct coroutine *task = current();
    block_thread(task, roots);
    int64_t result = write_bytes(stream, data, length);
    resume_thread(task);
    return result;
}

#ifndef _WIN32
KYOTO_ABI int64_t kyoto_syscall(const uintptr_t *args, size_t count)
{
    uintptr_t roots[5];
    save_thread_roots(roots);
    struct coroutine *task = current();
    block_thread(task, roots);
    uintptr_t values[6];
    for (size_t i = 0; i < 6; i++)
        values[i] = i < count ? args[count - 1 - i] : 0;
    register uintptr_t arg4 __asm__("r10") = values[3];
    register uintptr_t arg5 __asm__("r8") = values[4];
    register uintptr_t arg6 __asm__("r9") = values[5];
    int64_t result;
    __asm__ volatile("syscall" : "=a"(result)
                     : "0"(args[count]), "D"(values[0]), "S"(values[1]), "d"(values[2]),
                       "r"(arg4), "r"(arg5), "r"(arg6)
                     : "rcx", "r11", "memory");
    resume_thread(task);
    return result;
}
#endif

KYOTO_ABI __attribute__((noreturn)) void kyoto_io_exit(int64_t code)
{
#ifdef _WIN32
    ExitProcess((unsigned int)code);
#else
    register long number __asm__("rax") = 231; // exit_group
    __asm__ volatile("syscall" : "+a"(number) : "D"(code) : "rcx", "r11", "memory");
    __builtin_unreachable();
#endif
}

static void runtime_error(const char *message, size_t length)
{
    write_bytes(2, message, (int64_t)length);
    kyoto_io_exit(1);
}

static void out_of_memory(void)
{
    static const char message[] = "Kyoto: out of memory\n";
    runtime_error(message, sizeof(message) - 1);
}

static void invalid_union(void)
{
    static const char message[] = "Kyoto: wrong union variant\n";
    runtime_error(message, sizeof(message) - 1);
}
