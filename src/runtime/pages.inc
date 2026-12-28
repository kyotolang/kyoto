static void *map_pages(size_t size)
{
#ifdef _WIN32
    return VirtualAlloc(NULL, size, 0x3000, 0x04); // MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE
#else
    register long number __asm__("rax") = 9;
    register long address __asm__("rdi") = 0;
    register long length __asm__("rsi") = (long)size;
    register long protection __asm__("rdx") = 3;
    register long flags __asm__("r10") = 0x22;
    register long fd __asm__("r8") = -1;
    register long offset __asm__("r9") = 0;
    __asm__ volatile("syscall" : "+a"(number) : "D"(address), "S"(length),
                                                "d"(protection), "r"(flags), "r"(fd), "r"(offset) : "rcx", "r11", "memory");
    return number < 0 && number >= -4095 ? NULL : (void *)number;
#endif
}

static void unmap_pages(void *address, size_t size)
{
#ifdef _WIN32
    VirtualFree(address, 0, 0x8000); // MEM_RELEASE
#else
    register long number __asm__("rax") = 11;
    __asm__ volatile("syscall" : "+a"(number) : "D"(address), "S"((long)size)
                     : "rcx", "r11", "memory");
#endif
}
