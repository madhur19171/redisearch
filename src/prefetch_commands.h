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
#include "redismodule.h"
#include "util/logging.h"

// PREFETCH command constants
#define PREFETCH_DEFAULT_K 10
#define PREFETCH_DEFAULT_EF 50
#define PREFETCH_MAX_K 1000
#define PREFETCH_MAX_EF 10000

// PREFETCH command types
typedef enum {
    PREFETCH_TYPE_NEIGHBORS,    // Prefetch neighbor nodes
    PREFETCH_TYPE_METADATA,     // Prefetch node metadata  
    PREFETCH_TYPE_VECTORS,      // Prefetch vector data
    PREFETCH_TYPE_PATHS,        // Prefetch search paths
    PREFETCH_TYPE_WARMUP        // Warmup cache with popular nodes
} PrefetchType;

// PREFETCH command structure
typedef struct PrefetchParams {
    PrefetchType type;
    size_t k;                   // Number of neighbors/items to prefetch
    size_t ef;                  // Search effort parameter
    double radius;              // For range-based prefetching
    const char* fieldName;      // Vector field name
    const void* queryVector;    // Query vector for similarity-based prefetch
    size_t vectorLen;           // Length of query vector
    bool warmCache;             // Whether to warm cache
    bool async;                 // Asynchronous prefetching
} PrefetchParams;

// Function declarations for PREFETCH commands
int PrefetchNeighborsCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc);
int PrefetchMetadataCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc);
int PrefetchVectorsCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc);
int PrefetchPathsCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc);
int PrefetchWarmupCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc);
int PrefetchInfoCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc);

// Generic PREFETCH command handler
int PrefetchCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc);

// Helper functions
static int parsePrefetchParams(RedisModuleString **argv, int argc, PrefetchParams *params);
static int validatePrefetchParams(const PrefetchParams *params);
static int executePrefetchOperation(RedisModuleCtx *ctx, const char *indexName, const PrefetchParams *params);

// HNSW integration functions
static int prefetchHNSWNeighbors(RedisModuleCtx *ctx, void *hnswIndex, const PrefetchParams *params);
static int prefetchHNSWMetadata(RedisModuleCtx *ctx, void *hnswIndex, const PrefetchParams *params);
static int prefetchHNSWVectors(RedisModuleCtx *ctx, void *hnswIndex, const PrefetchParams *params);
static int prefetchHNSWPaths(RedisModuleCtx *ctx, void *hnswIndex, const PrefetchParams *params);
static int warmupHNSWCache(RedisModuleCtx *ctx, void *hnswIndex, const PrefetchParams *params);
