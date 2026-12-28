#pragma once

#include <stddef.h>
#include <stdint.h>
#include <internal/ast/node.h>

#ifdef _WIN32
int _fltused;
__declspec(dllimport) void *VirtualAlloc(void *, size_t, unsigned long, unsigned long);
__declspec(dllimport) int VirtualFree(void *, size_t, unsigned long);
__declspec(dllimport) void *GetStdHandle(unsigned long);
__declspec(dllimport) unsigned long GetLastError(void);
__declspec(dllimport) int ReadFile(void *, void *, unsigned long, unsigned long *, void *);
__declspec(dllimport) int WriteFile(void *, const void *, unsigned long, unsigned long *, void *);
__declspec(dllimport) const uint16_t *GetCommandLineW(void);
__declspec(dllimport) __attribute__((noreturn)) void ExitProcess(unsigned int);
__declspec(dllimport) void *CreateThread(void *, size_t, unsigned long (*)(void *), void *, unsigned long, unsigned long *);
__declspec(dllimport) int CloseHandle(void *);
__declspec(dllimport) void Sleep(unsigned long);
__declspec(dllimport) unsigned long GetActiveProcessorCount(unsigned short);
__declspec(dllimport) void *CreateEventW(void *, int, int, const uint16_t *);
__declspec(dllimport) int SetEvent(void *);
__declspec(dllimport) unsigned long WaitForSingleObject(void *, unsigned long);
__declspec(dllimport) void *ConvertThreadToFiberEx(void *, unsigned long);
__declspec(dllimport) int ConvertFiberToThread(void);
__declspec(dllimport) void *CreateFiberEx(size_t, size_t, unsigned long, void (*)(void *), void *);
__declspec(dllimport) void SwitchToFiber(void *);
__declspec(dllimport) void DeleteFiber(void *);
__declspec(dllimport) unsigned long TlsAlloc(void);
__declspec(dllimport) void *TlsGetValue(unsigned long);
__declspec(dllimport) int TlsSetValue(unsigned long, void *);
__declspec(dllimport) void GetCurrentThreadStackLimits(uintptr_t *, uintptr_t *);
// HACKHACK: just pray that Clang bridges calls to imported Win32 functions.
#define KYOTO_ABI __attribute__((sysv_abi))
#define ROOT_ATTRIBUTE
#else
#define KYOTO_ABI
#define ROOT_ATTRIBUTE __attribute__((weak))
#endif
