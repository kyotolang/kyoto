#pragma once

struct compilation;
void build(struct compilation *job, char **sources, int source_count, char *output);
