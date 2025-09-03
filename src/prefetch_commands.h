/*
 * Copyright (c) 2006-Present, Redis Ltd.
 * All rights reserved.
 *
 * Licensed under your choice of the Redis Source Available License 2.0
 * (RSALv2); or (b) the Server Side Public License v1 (SSPLv1); or (c) the
 * GNU Affero General Public License v3 (AGPLv3).
*/

#pragma once

#include <stdbool.h>
#include <dlfcn.h>
#include "redismodule.h"
#include "util/logging.h"

// PREFETCH command types for dynamic library management
typedef enum {
    PREFETCH_TYPE_LOAD,         // Load a prefetch policy library
    PREFETCH_TYPE_UNLOAD,       // Unload the current prefetch library
    PREFETCH_TYPE_RELOAD,       // Reload the current prefetch library
    PREFETCH_TYPE_STATUS,       // Get status of loaded prefetch library
    PREFETCH_TYPE_CONFIG        // Configure prefetch library parameters
} PrefetchType;

// Note: All prefetch library management is now handled by the HNSW layer
// through MKDPrefetchCommand and MKDLibraryHandler

// Function declarations for PREFETCH commands
int PrefetchLoadCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc);
int PrefetchUnloadCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc);
int PrefetchReloadCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc);
int PrefetchStatusCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc);
int PrefetchConfigCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc);

// Generic PREFETCH command handler
int PrefetchCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc);

// C bridge function to call HNSW prefetchCommand
int hnsw_call_prefetch_command(void* vecSimIndex, const char* subcommand, const char* params[], size_t paramCount);
