#pragma once
#include <stdint.h>
#include <stddef.h>
int pop_vfs_exists(const char *path);
int pop_vfs_dir_exists(const char *path);
void *pop_vfs_load_alloc(const char *path, int *out_size);
