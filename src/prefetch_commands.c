/*
 * Copyright (c) 2006-Present, Redis Ltd.
 * All rights reserved.
 *
 * Licensed under your choice of the Redis Source Available License 2.0
 * (RSALv2); or (b) the Server Side Public License v1 (SSPLv1); or
 * the GNU Affero General Public License v3 (AGPLv3).
*/

#include "prefetch_commands.h"
#include <string.h>
#include <stdlib.h>
#include <dlfcn.h>

// Required includes for index lookup and vector operations
#include "spec.h"
#include "vector_index.h"
#include "util/references.h"
#include "field_spec.h"

// PREFETCH command implementations

// PREFETCH.LOAD <index> <library_path> [NAME library_name] [CONFIG config_params]
int PrefetchLoadCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc) {
    if (argc < 2) {
        return RedisModule_WrongArity(ctx);
    }
    
    const char *indexName = RedisModule_StringPtrLen(argv[0], NULL);   // Index name (first arg after LOAD)
    const char *libraryPath = RedisModule_StringPtrLen(argv[1], NULL); // Library path (second arg after LOAD)
    const char *libraryName = "default";
    const char *configParams = NULL;
    
    // Parse optional parameters
    for (int i = 2; i < argc; i++) {
        const char *arg = RedisModule_StringPtrLen(argv[i], NULL);
        
        if (strcasecmp(arg, "NAME") == 0 && i + 1 < argc) {
            libraryName = RedisModule_StringPtrLen(argv[i + 1], NULL);
            i++;
        } else if (strcasecmp(arg, "CONFIG") == 0 && i + 1 < argc) {
            configParams = RedisModule_StringPtrLen(argv[i + 1], NULL);
            i++;
        }
    }
    
    // Log the prefetch query
    RedisModule_Log(ctx, "notice", "PREFETCH LOAD: index='%s', library_path='%s', library_name='%s'", 
                    indexName, libraryPath, libraryName);
    
    // Look up the index by name and call the HNSW prefetch function
    StrongRef ref = IndexSpec_LoadUnsafe(indexName);
    IndexSpec *spec = StrongRef_Get(ref);
    if (!spec) {
        return RedisModule_ReplyWithError(ctx, "Index not found");
    }
    
    // Find the first vector field in the index
    FieldSpec *vectorField = NULL;
    for (int i = 0; i < spec->numFields; i++) {
        if (FIELD_IS(&spec->fields[i], INDEXFLD_T_VECTOR)) {
            vectorField = &spec->fields[i];
            break;
        }
    }
    
    if (!vectorField) {
        return RedisModule_ReplyWithError(ctx, "No vector fields found in index");
    }
    
    // Get the formatted key for the vector field and open the vector index
    RedisModuleString *vectorFieldKey = IndexSpec_GetFormattedKey(spec, vectorField, INDEXFLD_T_VECTOR);
    VecSimIndex *vecIndex = openVectorIndex(spec, vectorFieldKey, false);
    if (!vecIndex) {
        return RedisModule_ReplyWithError(ctx, "Failed to open vector index");
    }
    
    // Call the C bridge function to interact with HNSW index
    const char* params[] = {libraryPath, libraryName, configParams};
    size_t paramCount = 3;
    
    int result = hnsw_call_prefetch_command(vecIndex, "LOAD", params, paramCount);
    
    if (result < 0) {
        switch (result) {
            case -1:
                return RedisModule_ReplyWithError(ctx, "Invalid parameters");
            case -4:
                return RedisModule_ReplyWithError(ctx, "Index is not an HNSW index");
            case -5:
                return RedisModule_ReplyWithError(ctx, "Unsupported vector data type");
            default:
                return RedisModule_ReplyWithError(ctx, "Failed to call HNSW prefetch command");
        }
    }
    
    RedisModule_ReplyWithArray(ctx, 6);
    RedisModule_ReplyWithSimpleString(ctx, "status");
    RedisModule_ReplyWithSimpleString(ctx, "loaded");
    RedisModule_ReplyWithSimpleString(ctx, "library");
    RedisModule_ReplyWithSimpleString(ctx, libraryName);
    RedisModule_ReplyWithSimpleString(ctx, "path");
    RedisModule_ReplyWithSimpleString(ctx, libraryPath);
    
    return REDISMODULE_OK;
}

// PREFETCH.UNLOAD <index>
int PrefetchUnloadCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc) {
    if (argc < 1) {
        return RedisModule_WrongArity(ctx);
    }
    
    const char *indexName = RedisModule_StringPtrLen(argv[0], NULL);
    
    // Log the prefetch query
    RedisModule_Log(ctx, "notice", "PREFETCH UNLOAD: index='%s'", indexName);
    
    // Look up the index by name and call the HNSW prefetch function
    StrongRef ref = IndexSpec_LoadUnsafe(indexName);
    IndexSpec *spec = StrongRef_Get(ref);
    if (!spec) {
        return RedisModule_ReplyWithError(ctx, "Index not found");
    }
    
    // Find the first vector field
    FieldSpec *vectorField = NULL;
    for (int i = 0; i < spec->numFields; i++) {
        if (FIELD_IS(&spec->fields[i], INDEXFLD_T_VECTOR)) {
            vectorField = &spec->fields[i];
            break;
        }
    }
    
    if (!vectorField) {
        return RedisModule_ReplyWithError(ctx, "No vector fields found in index");
    }

    // Get the formatted key for the vector field and open the vector index
    RedisModuleString *vectorFieldKey = IndexSpec_GetFormattedKey(spec, vectorField, INDEXFLD_T_VECTOR);
    VecSimIndex *vecIndex = openVectorIndex(spec, vectorFieldKey, false);
    if (!vecIndex) {
        return RedisModule_ReplyWithError(ctx, "Failed to open vector index");
    }

    // Call the C bridge function to interact with HNSW index
    const char* params[] = {indexName};
    size_t paramCount = 1;
    
    int result = hnsw_call_prefetch_command(vecIndex, "UNLOAD", params, paramCount);
    
    if (result < 0) {
        return RedisModule_ReplyWithError(ctx, "Failed to unload prefetch library");
    }
    
    RedisModule_ReplyWithArray(ctx, 2);
    RedisModule_ReplyWithSimpleString(ctx, "status");
    RedisModule_ReplyWithSimpleString(ctx, "unloaded");
    
    return REDISMODULE_OK;
}

// PREFETCH.RELOAD <index> <library_path> [NAME library_name] [CONFIG config_params]
int PrefetchReloadCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc) {
    if (argc < 2) {
        return RedisModule_WrongArity(ctx);
    }
    
    const char *indexName = RedisModule_StringPtrLen(argv[0], NULL);   // Index name (first arg after RELOAD)
    const char *libraryPath = RedisModule_StringPtrLen(argv[1], NULL); // Library path (second arg after RELOAD)
    const char *libraryName = "default";
    const char *configParams = NULL;
    
    // Parse optional parameters
    for (int i = 2; i < argc; i++) {
        const char *arg = RedisModule_StringPtrLen(argv[i], NULL);
        
        if (strcasecmp(arg, "NAME") == 0 && i + 1 < argc) {
            libraryName = RedisModule_StringPtrLen(argv[i + 1], NULL);
            i++;
        } else if (strcasecmp(arg, "CONFIG") == 0 && i + 1 < argc) {
            configParams = RedisModule_StringPtrLen(argv[i + 1], NULL);
            i++;
        }
    }
    
    // Log the prefetch query
    RedisModule_Log(ctx, "notice", "PREFETCH RELOAD: index='%s', library_path='%s', library_name='%s'", 
                    indexName, libraryPath, libraryName);
    
    // Look up the index by name and call the HNSW prefetch function
    StrongRef ref = IndexSpec_LoadUnsafe(indexName);
    IndexSpec *spec = StrongRef_Get(ref);
    if (!spec) {
        return RedisModule_ReplyWithError(ctx, "Index not found");
    }
    
    // Find the first vector field
    FieldSpec *vectorField = NULL;
    for (int i = 0; i < spec->numFields; i++) {
        if (FIELD_IS(&spec->fields[i], INDEXFLD_T_VECTOR)) {
            vectorField = &spec->fields[i];
            break;
        }
    }
    
    if (!vectorField) {
        return RedisModule_ReplyWithError(ctx, "No vector fields found in index");
    }

    // Get the formatted key for the vector field and open the vector index
    RedisModuleString *vectorFieldKey = IndexSpec_GetFormattedKey(spec, vectorField, INDEXFLD_T_VECTOR);
    VecSimIndex *vecIndex = openVectorIndex(spec, vectorFieldKey, false);
    if (!vecIndex) {
        return RedisModule_ReplyWithError(ctx, "Failed to open vector index");
    }
    
    // Call the C bridge function to interact with HNSW index
    const char* params[] = {libraryPath, libraryName, configParams};
    size_t paramCount = 3;
    
    int result = hnsw_call_prefetch_command(vecIndex, "RELOAD", params, paramCount);
    
    if (result < 0) {
        switch (result) {
            case -1:
                return RedisModule_ReplyWithError(ctx, "Invalid parameters");
            case -4:
                return RedisModule_ReplyWithError(ctx, "Index is not an HNSW index");
            case -5:
                return RedisModule_ReplyWithError(ctx, "Unsupported vector data type");
            default:
                return RedisModule_ReplyWithError(ctx, "Failed to call HNSW prefetch command");
        }
    }
    
    RedisModule_ReplyWithArray(ctx, 6);
    RedisModule_ReplyWithSimpleString(ctx, "status");
    RedisModule_ReplyWithSimpleString(ctx, "reloaded");
    RedisModule_ReplyWithSimpleString(ctx, "library");
    RedisModule_ReplyWithSimpleString(ctx, libraryName);
    RedisModule_ReplyWithSimpleString(ctx, "path");
    RedisModule_ReplyWithSimpleString(ctx, libraryPath);
    
    return REDISMODULE_OK;
}

// PREFETCH.STATUS <index>
int PrefetchStatusCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc) {
    if (argc < 1) {
        return RedisModule_WrongArity(ctx);
    }
    
    const char *indexName = RedisModule_StringPtrLen(argv[0], NULL);
    
    // Log the prefetch query
    RedisModule_Log(ctx, "notice", "PREFETCH STATUS: index='%s'", indexName);
    
    // Look up the index by name and call the HNSW prefetch function
    StrongRef ref = IndexSpec_LoadUnsafe(indexName);
    IndexSpec *spec = StrongRef_Get(ref);
    if (!spec) {
        return RedisModule_ReplyWithError(ctx, "Index not found");
    }
    
    // Find the first vector field
    FieldSpec *vectorField = NULL;
    for (int i = 0; i < spec->numFields; i++) {
        if (FIELD_IS(&spec->fields[i], INDEXFLD_T_VECTOR)) {
            vectorField = &spec->fields[i];
            break;
        }
    }
    
    if (!vectorField) {
        return RedisModule_ReplyWithError(ctx, "No vector fields found in index");
    }

    // Get the formatted key for the vector field and open the vector index
    RedisModuleString *vectorFieldKey = IndexSpec_GetFormattedKey(spec, vectorField, INDEXFLD_T_VECTOR);
    VecSimIndex *vecIndex = openVectorIndex(spec, vectorFieldKey, false);
    if (!vecIndex) {
        return RedisModule_ReplyWithError(ctx, "Failed to open vector index");
    }
    
    // Call the C bridge function to interact with HNSW index
    const char* params[] = {indexName};
    size_t paramCount = 1;
    
    int result = hnsw_call_prefetch_command(vecIndex, "STATUS", params, paramCount);
    
    // Always return status, even if the HNSW call failed
    RedisModule_ReplyWithArray(ctx, 4);
    RedisModule_ReplyWithSimpleString(ctx, "index");
    RedisModule_ReplyWithSimpleString(ctx, indexName);
    RedisModule_ReplyWithSimpleString(ctx, "status");
    
    if (result < 0) {
        RedisModule_ReplyWithSimpleString(ctx, "error_or_not_loaded");
    } else {
        RedisModule_ReplyWithSimpleString(ctx, "loaded");
    }
    
    return REDISMODULE_OK;
}

// PREFETCH.CONFIG <index> <policy_name> [PARAMS params]
int PrefetchConfigCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc) {
    if (argc < 2) {
        return RedisModule_WrongArity(ctx);
    }
    
    const char *indexName = RedisModule_StringPtrLen(argv[0], NULL);
    const char *policyName = RedisModule_StringPtrLen(argv[1], NULL);
    const char *params = NULL;
    
    // Parse optional parameters
    for (int i = 2; i < argc; i++) {
        const char *arg = RedisModule_StringPtrLen(argv[i], NULL);
        
        if (strcasecmp(arg, "PARAMS") == 0 && i + 1 < argc) {
            params = RedisModule_StringPtrLen(argv[i + 1], NULL);
            i++;
        }
    }
    
    // Log the prefetch query
    RedisModule_Log(ctx, "notice", "PREFETCH CONFIG: index='%s', policy='%s', params='%s'", 
                    indexName, policyName, params ? params : "none");
    
    // Look up the index by name and call the HNSW prefetch function
    StrongRef ref = IndexSpec_LoadUnsafe(indexName);
    IndexSpec *spec = StrongRef_Get(ref);
    if (!spec) {
        return RedisModule_ReplyWithError(ctx, "Index not found");
    }
    
    // Find the first vector field
    FieldSpec *vectorField = NULL;
    for (int i = 0; i < spec->numFields; i++) {
        if (FIELD_IS(&spec->fields[i], INDEXFLD_T_VECTOR)) {
            vectorField = &spec->fields[i];
            break;
        }
    }
    
    if (!vectorField) {
        return RedisModule_ReplyWithError(ctx, "No vector fields found in index");
    }

    // Get the formatted key for the vector field and open the vector index
    RedisModuleString *vectorFieldKey = IndexSpec_GetFormattedKey(spec, vectorField, INDEXFLD_T_VECTOR);
    VecSimIndex *vecIndex = openVectorIndex(spec, vectorFieldKey, false);
    if (!vecIndex) {
        return RedisModule_ReplyWithError(ctx, "Failed to open vector index");
    }
    
    // Call the C bridge function to interact with HNSW index
    const char* configParams[] = {policyName, params};
    size_t paramCount = params ? 2 : 1;
    
    int result = hnsw_call_prefetch_command(vecIndex, "CONFIG", configParams, paramCount);
    
    if (result < 0) {
        return RedisModule_ReplyWithError(ctx, "Failed to configure prefetch policy");
    }
    
    RedisModule_ReplyWithArray(ctx, 4);
    RedisModule_ReplyWithSimpleString(ctx, "status");
    RedisModule_ReplyWithSimpleString(ctx, "configured");
    RedisModule_ReplyWithSimpleString(ctx, "policy");
    RedisModule_ReplyWithSimpleString(ctx, policyName);
    
    return REDISMODULE_OK;
}

// Main PREFETCH command dispatcher
int PrefetchCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc) {
    if (argc < 2) {
        return RedisModule_WrongArity(ctx);
    }
    
    const char *subcommand = RedisModule_StringPtrLen(argv[1], NULL);
    
    if (strcasecmp(subcommand, "LOAD") == 0) {
        return PrefetchLoadCommand(ctx, argv + 2, argc - 2);
    } else if (strcasecmp(subcommand, "UNLOAD") == 0) {
        return PrefetchUnloadCommand(ctx, argv + 2, argc - 2);
    } else if (strcasecmp(subcommand, "RELOAD") == 0) {
        return PrefetchReloadCommand(ctx, argv + 2, argc - 2);
    } else if (strcasecmp(subcommand, "STATUS") == 0) {
        return PrefetchStatusCommand(ctx, argv + 2, argc - 2);
    } else if (strcasecmp(subcommand, "CONFIG") == 0) {
        return PrefetchConfigCommand(ctx, argv + 2, argc - 2);
    } else {
        return RedisModule_ReplyWithError(ctx, "Unknown PREFETCH subcommand. Available: LOAD, UNLOAD, RELOAD, STATUS, CONFIG");
    }
}
