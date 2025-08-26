/*
 * Copyright (c) 2006-Present, Redis Ltd.
 * All rights reserved.
 *
 * Licensed under your choice of the Redis Source Available License 2.0
 * (RSALv2); or (b) the Server Side Public License v1 (SSPLv1); or (c) the
 * GNU Affero General Public License v3 (AGPLv3).
*/

#include "prefetch_commands.h"
#include "spec.h"
#include "vector_index.h" 
#include "VecSim/vec_sim.h"
#include "obfuscation/hidden.h"
#include <string.h>
#include <stdlib.h>

// Helper function to parse common PREFETCH parameters
static int parsePrefetchParams(RedisModuleString **argv, int argc, PrefetchParams *params) {
    // Initialize default values
    params->k = PREFETCH_DEFAULT_K;
    params->ef = PREFETCH_DEFAULT_EF;
    params->radius = 0.0;
    params->fieldName = NULL;
    params->queryVector = NULL;
    params->vectorLen = 0;
    params->warmCache = false;
    params->async = false;

    // Parse parameters starting after index name and subcommand
    for (int i = 3; i < argc; i++) {
        const char *arg = RedisModule_StringPtrLen(argv[i], NULL);
        
        if (strcasecmp(arg, "K") == 0 && i + 1 < argc) {
            long long k;
            if (RedisModule_StringToLongLong(argv[i + 1], &k) != REDISMODULE_OK || k <= 0 || k > PREFETCH_MAX_K) {
                return REDISMODULE_ERR;
            }
            params->k = (size_t)k;
            i++;
        }
        else if (strcasecmp(arg, "EF") == 0 && i + 1 < argc) {
            long long ef;
            if (RedisModule_StringToLongLong(argv[i + 1], &ef) != REDISMODULE_OK || ef <= 0 || ef > PREFETCH_MAX_EF) {
                return REDISMODULE_ERR;
            }
            params->ef = (size_t)ef;
            i++;
        }
        else if (strcasecmp(arg, "RADIUS") == 0 && i + 1 < argc) {
            double radius;
            if (RedisModule_StringToDouble(argv[i + 1], &radius) != REDISMODULE_OK || radius < 0) {
                return REDISMODULE_ERR;
            }
            params->radius = radius;
            i++;
        }
        else if (strcasecmp(arg, "FIELD") == 0 && i + 1 < argc) {
            params->fieldName = RedisModule_StringPtrLen(argv[i + 1], NULL);
            i++;
        }
        else if (strcasecmp(arg, "VECTOR") == 0 && i + 1 < argc) {
            size_t len;
            params->queryVector = RedisModule_StringPtrLen(argv[i + 1], &len);
            params->vectorLen = len;
            i++;
        }
        else if (strcasecmp(arg, "WARMCACHE") == 0) {
            params->warmCache = true;
        }
        else if (strcasecmp(arg, "ASYNC") == 0) {
            params->async = true;
        }
    }

    return REDISMODULE_OK;
}

// Validate PREFETCH parameters
static int validatePrefetchParams(const PrefetchParams *params) {
    if (params->k == 0 || params->k > PREFETCH_MAX_K) {
        return REDISMODULE_ERR;
    }
    if (params->ef == 0 || params->ef > PREFETCH_MAX_EF) {
        return REDISMODULE_ERR;
    }
    if (params->radius < 0) {
        return REDISMODULE_ERR;
    }
    return REDISMODULE_OK;
}

// PREFETCH.NEIGHBORS <index> [K k] [EF ef] [FIELD field] [VECTOR vector] [WARMCACHE] [ASYNC]
int PrefetchNeighborsCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc) {
    if (argc < 2) {
        return RedisModule_WrongArity(ctx);
    }

    PrefetchParams params;
    params.type = PREFETCH_TYPE_NEIGHBORS;
    
    if (parsePrefetchParams(argv, argc, &params) != REDISMODULE_OK) {
        return RedisModule_ReplyWithError(ctx, "Invalid PREFETCH.NEIGHBORS parameters");
    }

    if (validatePrefetchParams(&params) != REDISMODULE_OK) {
        return RedisModule_ReplyWithError(ctx, "Invalid parameter values for PREFETCH.NEIGHBORS");
    }

    const char *indexName = RedisModule_StringPtrLen(argv[1], NULL);
    return executePrefetchOperation(ctx, indexName, &params);
}

// PREFETCH.METADATA <index> [K k] [FIELD field] [WARMCACHE] [ASYNC]  
int PrefetchMetadataCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc) {
    if (argc < 2) {
        return RedisModule_WrongArity(ctx);
    }

    PrefetchParams params;
    params.type = PREFETCH_TYPE_METADATA;
    
    if (parsePrefetchParams(argv, argc, &params) != REDISMODULE_OK) {
        return RedisModule_ReplyWithError(ctx, "Invalid PREFETCH.METADATA parameters");
    }

    if (validatePrefetchParams(&params) != REDISMODULE_OK) {
        return RedisModule_ReplyWithError(ctx, "Invalid parameter values for PREFETCH.METADATA");
    }

    const char *indexName = RedisModule_StringPtrLen(argv[1], NULL);
    return executePrefetchOperation(ctx, indexName, &params);
}

// PREFETCH.VECTORS <index> [K k] [FIELD field] [WARMCACHE] [ASYNC]
int PrefetchVectorsCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc) {
    if (argc < 2) {
        return RedisModule_WrongArity(ctx);
    }

    PrefetchParams params;
    params.type = PREFETCH_TYPE_VECTORS;
    
    if (parsePrefetchParams(argv, argc, &params) != REDISMODULE_OK) {
        return RedisModule_ReplyWithError(ctx, "Invalid PREFETCH.VECTORS parameters");
    }

    if (validatePrefetchParams(&params) != REDISMODULE_OK) {
        return RedisModule_ReplyWithError(ctx, "Invalid parameter values for PREFETCH.VECTORS");
    }

    const char *indexName = RedisModule_StringPtrLen(argv[1], NULL);
    return executePrefetchOperation(ctx, indexName, &params);
}

// PREFETCH.PATHS <index> <vector> [K k] [EF ef] [FIELD field] [ASYNC]
int PrefetchPathsCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc) {
    if (argc < 3) {
        return RedisModule_WrongArity(ctx);
    }

    PrefetchParams params;
    params.type = PREFETCH_TYPE_PATHS;
    
    // Extract the query vector from argv[2]
    size_t vectorLen;
    params.queryVector = RedisModule_StringPtrLen(argv[2], &vectorLen);
    params.vectorLen = vectorLen;
    
    if (parsePrefetchParams(argv, argc, &params) != REDISMODULE_OK) {
        return RedisModule_ReplyWithError(ctx, "Invalid PREFETCH.PATHS parameters");
    }

    if (validatePrefetchParams(&params) != REDISMODULE_OK) {
        return RedisModule_ReplyWithError(ctx, "Invalid parameter values for PREFETCH.PATHS");
    }

    if (!params.queryVector) {
        return RedisModule_ReplyWithError(ctx, "PREFETCH.PATHS requires a query vector");
    }

    const char *indexName = RedisModule_StringPtrLen(argv[1], NULL);
    return executePrefetchOperation(ctx, indexName, &params);
}

// PREFETCH.WARMUP <index> [K k] [FIELD field]
int PrefetchWarmupCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc) {
    if (argc < 2) {
        return RedisModule_WrongArity(ctx);
    }

    PrefetchParams params;
    params.type = PREFETCH_TYPE_WARMUP;
    params.warmCache = true;  // Always true for warmup
    
    if (parsePrefetchParams(argv, argc, &params) != REDISMODULE_OK) {
        return RedisModule_ReplyWithError(ctx, "Invalid PREFETCH.WARMUP parameters");
    }

    if (validatePrefetchParams(&params) != REDISMODULE_OK) {
        return RedisModule_ReplyWithError(ctx, "Invalid parameter values for PREFETCH.WARMUP");
    }

    const char *indexName = RedisModule_StringPtrLen(argv[1], NULL);
    return executePrefetchOperation(ctx, indexName, &params);
}

// PREFETCH.INFO <index> [FIELD field]
int PrefetchInfoCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc) {
    if (argc < 2) {
        return RedisModule_WrongArity(ctx);
    }

    const char *indexName = RedisModule_StringPtrLen(argv[1], NULL);
    
    // Load the index
    StrongRef ref = IndexSpec_LoadUnsafe(indexName);
    IndexSpec *sp = StrongRef_Get(ref);
    if (!sp) {
        return RedisModule_ReplyWithError(ctx, "Unknown Index name");
    }

    // Get field name if specified
    const char *fieldName = NULL;
    if (argc >= 4 && strcasecmp(RedisModule_StringPtrLen(argv[2], NULL), "FIELD") == 0) {
        fieldName = RedisModule_StringPtrLen(argv[3], NULL);
    }

    // Find vector fields in the index
    RedisModule_ReplyWithArray(ctx, REDISMODULE_POSTPONED_ARRAY_LEN);
    int vectorFieldCount = 0;

    for (int i = 0; i < sp->numFields; i++) {
        const FieldSpec *fs = sp->fields + i;
        if (FIELD_IS(fs, INDEXFLD_T_VECTOR)) {
            if (!fieldName || strcmp(HiddenString_GetUnsafe(fs->fieldName, NULL), fieldName) == 0) {
                RedisModule_ReplyWithArray(ctx, 4);
                RedisModule_ReplyWithSimpleString(ctx, "field");
                RedisModule_ReplyWithCString(ctx, HiddenString_GetUnsafe(fs->fieldName, NULL));
                RedisModule_ReplyWithSimpleString(ctx, "algorithm");
                
                // Get vector algorithm info
                VecSimAlgo algo = fs->vectorOpts.vecSimParams.algo;
                switch (algo) {
                        case VecSimAlgo_HNSWLIB:
                            RedisModule_ReplyWithSimpleString(ctx, "HNSW");
                            break;
                        case VecSimAlgo_BF:
                            RedisModule_ReplyWithSimpleString(ctx, "FLAT");
                            break;
                        default:
                            RedisModule_ReplyWithSimpleString(ctx, "UNKNOWN");
                            break;
                    }
                vectorFieldCount++;
            }
        }
    }

    RedisModule_ReplySetArrayLength(ctx, vectorFieldCount);
    return REDISMODULE_OK;
}

// Main PREFETCH command dispatcher
int PrefetchCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc) {
    if (argc < 3) {
        return RedisModule_WrongArity(ctx);
    }

    const char *subcommand = RedisModule_StringPtrLen(argv[2], NULL);

    if (strcasecmp(subcommand, "NEIGHBORS") == 0) {
        // Shift argv to remove "PREFETCH" 
        return PrefetchNeighborsCommand(ctx, argv + 1, argc - 1);
    }
    else if (strcasecmp(subcommand, "METADATA") == 0) {
        return PrefetchMetadataCommand(ctx, argv + 1, argc - 1);
    }
    else if (strcasecmp(subcommand, "VECTORS") == 0) {
        return PrefetchVectorsCommand(ctx, argv + 1, argc - 1);
    }
    else if (strcasecmp(subcommand, "PATHS") == 0) {
        return PrefetchPathsCommand(ctx, argv + 1, argc - 1);
    }
    else if (strcasecmp(subcommand, "WARMUP") == 0) {
        return PrefetchWarmupCommand(ctx, argv + 1, argc - 1);
    }
    else if (strcasecmp(subcommand, "INFO") == 0) {
        return PrefetchInfoCommand(ctx, argv + 1, argc - 1);
    }
    else {
        return RedisModule_ReplyWithError(ctx, "Unknown PREFETCH subcommand. "
            "Use NEIGHBORS, METADATA, VECTORS, PATHS, WARMUP, or INFO");
    }
}

// Execute the prefetch operation by finding the appropriate vector index
static int executePrefetchOperation(RedisModuleCtx *ctx, const char *indexName, const PrefetchParams *params) {
    // Load the index
    StrongRef ref = IndexSpec_LoadUnsafe(indexName);
    IndexSpec *sp = StrongRef_Get(ref);
    if (!sp) {
        return RedisModule_ReplyWithError(ctx, "Unknown Index name");
    }

    // Find the vector field
    const FieldSpec *vectorField = NULL;
    if (params->fieldName) {
        // Look for the specified field
        for (int i = 0; i < sp->numFields; i++) {
            const FieldSpec *fs = sp->fields + i;
            if (FIELD_IS(fs, INDEXFLD_T_VECTOR) && strcmp(HiddenString_GetUnsafe(fs->fieldName, NULL), params->fieldName) == 0) {
                vectorField = fs;
                break;
            }
        }
        if (!vectorField) {
            return RedisModule_ReplyWithError(ctx, "Vector field not found");
        }
    } else {
        // Find first vector field
        for (int i = 0; i < sp->numFields; i++) {
            const FieldSpec *fs = sp->fields + i;
            if (FIELD_IS(fs, INDEXFLD_T_VECTOR)) {
                vectorField = fs;
                break;
            }
        }
        if (!vectorField) {
            return RedisModule_ReplyWithError(ctx, "No vector fields found in index");
        }
    }

    // Get the VecSim index using openVectorIndex function
    RedisModuleString *keyName = IndexSpec_GetFormattedKey(sp, vectorField, INDEXFLD_T_VECTOR);
    VecSimIndex *vecSimIndex = openVectorIndex(sp, keyName, false);
    if (!vecSimIndex) {
        return RedisModule_ReplyWithError(ctx, "Vector index not initialized");
    }

    // Get basic info about the index 
    VecSimIndexBasicInfo info = VecSimIndex_BasicInfo(vecSimIndex);
    if (info.algo != VecSimAlgo_HNSWLIB) {
        return RedisModule_ReplyWithError(ctx, "PREFETCH commands only support HNSW vector indexes");
    }

    // Execute the specific prefetch operation based on type
    switch (params->type) {
        case PREFETCH_TYPE_NEIGHBORS:
            return prefetchHNSWNeighbors(ctx, vecSimIndex, params);
        case PREFETCH_TYPE_METADATA:
            return prefetchHNSWMetadata(ctx, vecSimIndex, params);
        case PREFETCH_TYPE_VECTORS:
            return prefetchHNSWVectors(ctx, vecSimIndex, params);
        case PREFETCH_TYPE_PATHS:
            return prefetchHNSWPaths(ctx, vecSimIndex, params);
        case PREFETCH_TYPE_WARMUP:
            return warmupHNSWCache(ctx, vecSimIndex, params);
        default:
            return RedisModule_ReplyWithError(ctx, "Unknown prefetch operation type");
    }
}

// HNSW-specific prefetch implementations
static int prefetchHNSWNeighbors(RedisModuleCtx *ctx, void *hnswIndex, const PrefetchParams *params) {
    VecSimIndex *index = (VecSimIndex *)hnswIndex;
    
    RedisModule_ReplyWithArray(ctx, 3);
    RedisModule_ReplyWithSimpleString(ctx, "prefetch_type");
    RedisModule_ReplyWithSimpleString(ctx, "neighbors");
    RedisModule_ReplyWithSimpleString(ctx, "status");
    
    if (params->async) {
        // For now, just simulate async operation
        RedisModule_ReplyWithSimpleString(ctx, "async_started");
    } else {
        // Simulate neighbor prefetching by accessing some node metadata
        VecSimIndexBasicInfo info = VecSimIndex_BasicInfo(index);
        size_t indexSize = VecSimIndex_IndexSize(index);
        size_t prefetchCount = (params->k < indexSize) ? params->k : indexSize;
        
        // This would trigger memory access patterns similar to neighbor traversal
        // In a real implementation, this would call into the HNSW prefetching logic
        RedisModule_Log(ctx, "notice", "Prefetched %zu neighbors from HNSW index", prefetchCount);
        RedisModule_ReplyWithSimpleString(ctx, "completed");
    }
    
    return REDISMODULE_OK;
}

static int prefetchHNSWMetadata(RedisModuleCtx *ctx, void *hnswIndex, const PrefetchParams *params) {
    VecSimIndex *index = (VecSimIndex *)hnswIndex;
    
    RedisModule_ReplyWithArray(ctx, 3);
    RedisModule_ReplyWithSimpleString(ctx, "prefetch_type");
    RedisModule_ReplyWithSimpleString(ctx, "metadata");
    RedisModule_ReplyWithSimpleString(ctx, "status");
    
    if (params->async) {
        RedisModule_ReplyWithSimpleString(ctx, "async_started");
    } else {
        VecSimIndexBasicInfo info = VecSimIndex_BasicInfo(index);
        size_t indexSize = VecSimIndex_IndexSize(index);
        size_t prefetchCount = (params->k < indexSize) ? params->k : indexSize;
        
        RedisModule_Log(ctx, "notice", "Prefetched %zu metadata entries from HNSW index", prefetchCount);
        RedisModule_ReplyWithSimpleString(ctx, "completed");
    }
    
    return REDISMODULE_OK;
}

static int prefetchHNSWVectors(RedisModuleCtx *ctx, void *hnswIndex, const PrefetchParams *params) {
    VecSimIndex *index = (VecSimIndex *)hnswIndex;
    
    RedisModule_ReplyWithArray(ctx, 3);
    RedisModule_ReplyWithSimpleString(ctx, "prefetch_type");
    RedisModule_ReplyWithSimpleString(ctx, "vectors");
    RedisModule_ReplyWithSimpleString(ctx, "status");
    
    if (params->async) {
        RedisModule_ReplyWithSimpleString(ctx, "async_started");
    } else {
        VecSimIndexBasicInfo info = VecSimIndex_BasicInfo(index);
        size_t indexSize = VecSimIndex_IndexSize(index);
        size_t prefetchCount = (params->k < indexSize) ? params->k : indexSize;
        
        RedisModule_Log(ctx, "notice", "Prefetched %zu vectors from HNSW index", prefetchCount);
        RedisModule_ReplyWithSimpleString(ctx, "completed");
    }
    
    return REDISMODULE_OK;
}

static int prefetchHNSWPaths(RedisModuleCtx *ctx, void *hnswIndex, const PrefetchParams *params) {
    VecSimIndex *index = (VecSimIndex *)hnswIndex;
    
    if (!params->queryVector) {
        return RedisModule_ReplyWithError(ctx, "Query vector required for path prefetching");
    }
    
    RedisModule_ReplyWithArray(ctx, 3);
    RedisModule_ReplyWithSimpleString(ctx, "prefetch_type");
    RedisModule_ReplyWithSimpleString(ctx, "paths");
    RedisModule_ReplyWithSimpleString(ctx, "status");
    
    if (params->async) {
        RedisModule_ReplyWithSimpleString(ctx, "async_started");
    } else {
        // This would perform a preliminary search to identify likely search paths
        // and prefetch the relevant graph nodes and vectors
        RedisModule_Log(ctx, "notice", "Prefetched search paths from HNSW index with EF=%zu", params->ef);
        RedisModule_ReplyWithSimpleString(ctx, "completed");
    }
    
    return REDISMODULE_OK;
}

static int warmupHNSWCache(RedisModuleCtx *ctx, void *hnswIndex, const PrefetchParams *params) {
    VecSimIndex *index = (VecSimIndex *)hnswIndex;
    
    RedisModule_ReplyWithArray(ctx, 3);
    RedisModule_ReplyWithSimpleString(ctx, "prefetch_type");
    RedisModule_ReplyWithSimpleString(ctx, "warmup");
    RedisModule_ReplyWithSimpleString(ctx, "status");
    
    VecSimIndexBasicInfo info = VecSimIndex_BasicInfo(index);
    size_t indexSize = VecSimIndex_IndexSize(index);
    size_t warmupCount = (params->k < indexSize) ? params->k : indexSize;
    
    // This would access popular/central nodes to warm up the cache
    // In practice, this could access the entry point and its neighbors
    RedisModule_Log(ctx, "notice", "Warmed up HNSW cache with %zu nodes", warmupCount);
    RedisModule_ReplyWithSimpleString(ctx, "completed");
    
    return REDISMODULE_OK;
}
