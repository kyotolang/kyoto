#define _XOPEN_SOURCE 700
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>

#include "host.h"
#include <internal/util/util.h>

static int host_spawn(char *const args[], FILE *capture)
{
    pid_t child = fork();
    if (child < 0)
        fatalf("cannot start %s: %s\n", args[0], strerror(errno));
    if (child == 0)
    {
        if (capture && (dup2(fileno(capture), STDOUT_FILENO) < 0 ||
                        dup2(fileno(capture), STDERR_FILENO) < 0))
        {
            dprintf(fileno(capture), "cannot redirect test output: %s\n", strerror(errno));
            _exit(127);
        }
        if (capture && fileno(capture) > STDERR_FILENO)
            close(fileno(capture));
        execvp(args[0], args);
        fprintf(stderr, "cannot run %s: %s\n", args[0], strerror(errno));
        _exit(127);
    }
    int status;
    pid_t result;
    do
        result = waitpid(child, &status, 0);
    while (result < 0 && errno == EINTR);
    if (result < 0)
        fatalf("cannot wait for %s: %s\n", args[0], strerror(errno));
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

int host_run(char *const args[])
{
    return host_spawn(args, NULL);
}

int host_run_captured(char *const args[], FILE *capture)
{
    return host_spawn(args, capture);
}
