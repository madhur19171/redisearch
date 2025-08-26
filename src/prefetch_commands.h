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

// Dynamic library interface structure
typedef struct PrefetchLibraryInterface {
    void *handle;                           // dlopen handle
    char *library_path;                     // Path to the loaded library
    char *library_name;                     // Name/identifier of the library
    bool is_loaded;                         // Whether library is currently loaded
    
    // Function pointers to library interface
    int (*init_prefetcher)(void *hnsw_index, const char *config);
    int (*cleanup_prefetcher)(void);
    int (*set_policy)(const char *policy_name, const char *params);
    int (*get_status)(char *status_buffer, size_t buffer_size);
    int (*execute_prefetch)(void *context);
} PrefetchLibraryInterface;

// PREFETCH command structure
typedef struct PrefetchParams {
    PrefetchType type;
    const char* libraryPath;        // Path to dynamic library to load
    const char* libraryName;        // Name/identifier for the library
    const char* configParams;       // Configuration parameters
    const char* policyName;         // Policy name for configuration
    bool forceReload;               // Force reload even if same library
} PrefetchParams;

// Global prefetch library state
extern PrefetchLibraryInterface g_prefetch_lib;

// Function declarations for PREFETCH commands
int PrefetchLoadCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc);
int PrefetchUnloadCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc);
int PrefetchReloadCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc);
int PrefetchStatusCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc);
int PrefetchConfigCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc);

// Generic PREFETCH command handler
int PrefetchCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc);

// Dynamic library management functions
int loadPrefetchLibrary(RedisModuleCtx *ctx, const char *libraryPath, const char *libraryName);
int unloadPrefetchLibrary(RedisModuleCtx *ctx);
int reloadPrefetchLibrary(RedisModuleCtx *ctx);
int getPrefetchLibraryStatus(RedisModuleCtx *ctx, char *status_buffer, size_t buffer_size);

// Shim layer interface functions
int shimInitPrefetcher(void *hnsw_index, const char *config);
int shimCleanupPrefetcher(void);
int shimSetPolicy(const char *policy_name, const char *params);
int shimGetStatus(char *status_buffer, size_t buffer_size);
int shimExecutePrefetch(void *context);

// HNSW integration functions
static int prefetchHNSWNeighbors(RedisModuleCtx *ctx, void *hnswIndex, const PrefetchParams *params);
static int prefetchHNSWMetadata(RedisModuleCtx *ctx, void *hnswIndex, const PrefetchParams *params);
static int prefetchHNSWVectors(RedisModuleCtx *ctx, void *hnswIndex, const PrefetchParams *params);
static int prefetchHNSWPaths(RedisModuleCtx *ctx, void *hnswIndex, const PrefetchParams *params);
static int warmupHNSWCache(RedisModuleCtx *ctx, void *hnswIndex, const PrefetchParams *params);
