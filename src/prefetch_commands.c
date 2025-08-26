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

// Global prefetch library state
PrefetchLibraryInterface g_prefetch_lib = {
    .handle = NULL,
    .library_path = NULL,
    .library_name = NULL,
    .is_loaded = false,
    .init_prefetcher = NULL,
    .cleanup_prefetcher = NULL,
    .set_policy = NULL,
    .get_status = NULL,
    .execute_prefetch = NULL
};

// Dynamic library management functions

int loadPrefetchLibrary(RedisModuleCtx *ctx, const char *libraryPath, const char *libraryName) {
    // Unload existing library if loaded
    if (g_prefetch_lib.is_loaded) {
        unloadPrefetchLibrary(ctx);
    }
    
    // Load the dynamic library
    g_prefetch_lib.handle = dlopen(libraryPath, RTLD_LAZY);
    if (!g_prefetch_lib.handle) {
        RedisModule_Log(ctx, "warning", "PREFETCH: Failed to load library %s: %s", libraryPath, dlerror());
        return REDISMODULE_ERR;
    }
    
    // Clear any existing error
    dlerror();
    
    // Load function symbols from the library
    g_prefetch_lib.init_prefetcher = dlsym(g_prefetch_lib.handle, "init_prefetcher");
    g_prefetch_lib.cleanup_prefetcher = dlsym(g_prefetch_lib.handle, "cleanup_prefetcher");
    g_prefetch_lib.set_policy = dlsym(g_prefetch_lib.handle, "set_policy");
    g_prefetch_lib.get_status = dlsym(g_prefetch_lib.handle, "get_status");
    g_prefetch_lib.execute_prefetch = dlsym(g_prefetch_lib.handle, "execute_prefetch");
    
    char *error = dlerror();
    if (error != NULL) {
        RedisModule_Log(ctx, "warning", "PREFETCH: Error loading symbols from %s: %s", libraryPath, error);
        dlclose(g_prefetch_lib.handle);
        g_prefetch_lib.handle = NULL;
        return REDISMODULE_ERR;
    }
    
    // Store library information
    if (g_prefetch_lib.library_path) {
        free(g_prefetch_lib.library_path);
    }
    if (g_prefetch_lib.library_name) {
        free(g_prefetch_lib.library_name);
    }
    
    g_prefetch_lib.library_path = strdup(libraryPath);
    g_prefetch_lib.library_name = strdup(libraryName);
    g_prefetch_lib.is_loaded = true;
    
    RedisModule_Log(ctx, "notice", "PREFETCH: Successfully loaded library %s (%s)", libraryName, libraryPath);
    return REDISMODULE_OK;
}

int unloadPrefetchLibrary(RedisModuleCtx *ctx) {
    if (!g_prefetch_lib.is_loaded || !g_prefetch_lib.handle) {
        return REDISMODULE_ERR; // Nothing to unload
    }
    
    // Call cleanup function if available
    if (g_prefetch_lib.cleanup_prefetcher) {
        g_prefetch_lib.cleanup_prefetcher();
    }
    
    // Close the library
    if (dlclose(g_prefetch_lib.handle) != 0) {
        RedisModule_Log(ctx, "warning", "PREFETCH: Error unloading library: %s", dlerror());
        return REDISMODULE_ERR;
    }
    
    // Reset state
    if (g_prefetch_lib.library_path) {
        free(g_prefetch_lib.library_path);
        g_prefetch_lib.library_path = NULL;
    }
    if (g_prefetch_lib.library_name) {
        free(g_prefetch_lib.library_name);
        g_prefetch_lib.library_name = NULL;
    }
    
    g_prefetch_lib.handle = NULL;
    g_prefetch_lib.is_loaded = false;
    g_prefetch_lib.init_prefetcher = NULL;
    g_prefetch_lib.cleanup_prefetcher = NULL;
    g_prefetch_lib.set_policy = NULL;
    g_prefetch_lib.get_status = NULL;
    g_prefetch_lib.execute_prefetch = NULL;
    
    RedisModule_Log(ctx, "notice", "PREFETCH: Successfully unloaded library");
    return REDISMODULE_OK;
}

int reloadPrefetchLibrary(RedisModuleCtx *ctx) {
    if (!g_prefetch_lib.is_loaded || !g_prefetch_lib.library_path) {
        return REDISMODULE_ERR; // Nothing to reload
    }
    
    char *path = strdup(g_prefetch_lib.library_path);
    char *name = strdup(g_prefetch_lib.library_name);
    
    unloadPrefetchLibrary(ctx);
    int result = loadPrefetchLibrary(ctx, path, name);
    
    free(path);
    free(name);
    
    return result;
}

int getPrefetchLibraryStatus(RedisModuleCtx *ctx, char *status_buffer, size_t buffer_size) {
    if (!g_prefetch_lib.is_loaded) {
        snprintf(status_buffer, buffer_size, "No prefetch library loaded");
        return 0;
    }
    
    if (g_prefetch_lib.get_status) {
        return g_prefetch_lib.get_status(status_buffer, buffer_size);
    } else {
        snprintf(status_buffer, buffer_size, "Library: %s (%s) - Status function not available", 
                 g_prefetch_lib.library_name ? g_prefetch_lib.library_name : "unknown",
                 g_prefetch_lib.library_path ? g_prefetch_lib.library_path : "unknown");
        return strlen(status_buffer);
    }
}

// Shim layer interface functions

int shimInitPrefetcher(void *hnsw_index, const char *config) {
    if (!g_prefetch_lib.is_loaded || !g_prefetch_lib.init_prefetcher) {
        return -1; // No library loaded or function not available
    }
    return g_prefetch_lib.init_prefetcher(hnsw_index, config);
}

int shimCleanupPrefetcher(void) {
    if (!g_prefetch_lib.is_loaded || !g_prefetch_lib.cleanup_prefetcher) {
        return -1;
    }
    return g_prefetch_lib.cleanup_prefetcher();
}

int shimSetPolicy(const char *policy_name, const char *params) {
    if (!g_prefetch_lib.is_loaded || !g_prefetch_lib.set_policy) {
        return -1;
    }
    return g_prefetch_lib.set_policy(policy_name, params);
}

int shimGetStatus(char *status_buffer, size_t buffer_size) {
    if (!g_prefetch_lib.is_loaded || !g_prefetch_lib.get_status) {
        snprintf(status_buffer, buffer_size, "No prefetch library loaded");
        return -1;
    }
    return g_prefetch_lib.get_status(status_buffer, buffer_size);
}

int shimExecutePrefetch(void *context) {
    if (!g_prefetch_lib.is_loaded || !g_prefetch_lib.execute_prefetch) {
        return -1;
    }
    return g_prefetch_lib.execute_prefetch(context);
}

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
    
    // Log the prefetch query
    RedisModule_Log(ctx, "notice", "PREFETCH LOAD: index='%s', library_path='%s'", indexName, libraryPath);
    
    // Parse optional parameters
    for (int i = 2; i < argc; i++) {
        const char *arg = RedisModule_StringPtrLen(argv[i], NULL);
        
        if (strcasecmp(arg, "NAME") == 0 && i + 1 < argc) {
            libraryName = RedisModule_StringPtrLen(argv[i + 1], NULL);
            RedisModule_Log(ctx, "notice", "PREFETCH LOAD: library_name='%s'", libraryName);
            i++;
        } else if (strcasecmp(arg, "CONFIG") == 0 && i + 1 < argc) {
            configParams = RedisModule_StringPtrLen(argv[i + 1], NULL);
            RedisModule_Log(ctx, "notice", "PREFETCH LOAD: config_params='%s'", configParams);
            i++;
        }
    }
    
    // Skip index validation for now - just proceed with library loading
    RedisModule_Log(ctx, "notice", "PREFETCH LOAD: Attempting to load library");
    
    // Load the prefetch library
    if (loadPrefetchLibrary(ctx, libraryPath, libraryName) != REDISMODULE_OK) {
        RedisModule_Log(ctx, "warning", "PREFETCH LOAD: Failed to load library");
        return RedisModule_ReplyWithError(ctx, "Failed to load prefetch library");
    }
    
    RedisModule_Log(ctx, "notice", "PREFETCH LOAD: Library loaded successfully");
    
    // Initialize the prefetcher with the HNSW index (simplified for now)
    if (g_prefetch_lib.init_prefetcher) {
        RedisModule_Log(ctx, "notice", "PREFETCH LOAD: Calling init_prefetcher");
        g_prefetch_lib.init_prefetcher(NULL, configParams);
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
    
    // Skip index validation for now
    
    if (!g_prefetch_lib.is_loaded) {
        RedisModule_Log(ctx, "warning", "PREFETCH UNLOAD: No library loaded to unload");
        return RedisModule_ReplyWithError(ctx, "No prefetch library loaded");
    }
    
    RedisModule_Log(ctx, "notice", "PREFETCH UNLOAD: Unloading library '%s'", 
                    g_prefetch_lib.library_name ? g_prefetch_lib.library_name : "unknown");
    
    if (unloadPrefetchLibrary(ctx) != REDISMODULE_OK) {
        RedisModule_Log(ctx, "warning", "PREFETCH UNLOAD: Failed to unload library");
        return RedisModule_ReplyWithError(ctx, "Failed to unload prefetch library");
    }
    
    RedisModule_Log(ctx, "notice", "PREFETCH UNLOAD: Library unloaded successfully");
    
    RedisModule_ReplyWithArray(ctx, 2);
    RedisModule_ReplyWithSimpleString(ctx, "status");
    RedisModule_ReplyWithSimpleString(ctx, "unloaded");
    
    return REDISMODULE_OK;
}

// PREFETCH.RELOAD <index>
int PrefetchReloadCommand(RedisModuleCtx *ctx, RedisModuleString **argv, int argc) {
    if (argc < 1) {
        return RedisModule_WrongArity(ctx);
    }
    
    const char *indexName = RedisModule_StringPtrLen(argv[0], NULL);
    
    // Log the prefetch query
    RedisModule_Log(ctx, "notice", "PREFETCH RELOAD: index='%s'", indexName);
    
    // Skip index validation for now
    
    if (!g_prefetch_lib.is_loaded) {
        RedisModule_Log(ctx, "warning", "PREFETCH RELOAD: No library loaded to reload");
        return RedisModule_ReplyWithError(ctx, "No prefetch library loaded to reload");
    }
    
    RedisModule_Log(ctx, "notice", "PREFETCH RELOAD: Reloading library '%s'", 
                    g_prefetch_lib.library_name ? g_prefetch_lib.library_name : "unknown");
    
    if (reloadPrefetchLibrary(ctx) != REDISMODULE_OK) {
        RedisModule_Log(ctx, "warning", "PREFETCH RELOAD: Failed to reload library");
        return RedisModule_ReplyWithError(ctx, "Failed to reload prefetch library");
    }
    
    RedisModule_Log(ctx, "notice", "PREFETCH RELOAD: Library reloaded successfully");
    
    RedisModule_ReplyWithArray(ctx, 4);
    RedisModule_ReplyWithSimpleString(ctx, "status");
    RedisModule_ReplyWithSimpleString(ctx, "reloaded");
    RedisModule_ReplyWithSimpleString(ctx, "library");
    RedisModule_ReplyWithSimpleString(ctx, g_prefetch_lib.library_name ? g_prefetch_lib.library_name : "unknown");
    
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
    
    // For now, skip index validation to test basic functionality
    // TODO: Fix index validation later
    
    char status_buffer[1024];
    getPrefetchLibraryStatus(ctx, status_buffer, sizeof(status_buffer));
    
    RedisModule_Log(ctx, "notice", "PREFETCH STATUS: library_loaded=%s", 
                    g_prefetch_lib.is_loaded ? "true" : "false");
    
    if (!g_prefetch_lib.is_loaded) {
        RedisModule_Log(ctx, "notice", "PREFETCH STATUS: No library currently loaded");
        RedisModule_ReplyWithArray(ctx, 4);
        RedisModule_ReplyWithSimpleString(ctx, "index");
        RedisModule_ReplyWithSimpleString(ctx, indexName);
        RedisModule_ReplyWithSimpleString(ctx, "status");
        RedisModule_ReplyWithSimpleString(ctx, "no_library_loaded");
    } else {
        RedisModule_Log(ctx, "notice", "PREFETCH STATUS: Library loaded - name='%s', path='%s'",
                        g_prefetch_lib.library_name ? g_prefetch_lib.library_name : "unknown",
                        g_prefetch_lib.library_path ? g_prefetch_lib.library_path : "unknown");
        RedisModule_ReplyWithArray(ctx, 10);
        RedisModule_ReplyWithSimpleString(ctx, "index");
        RedisModule_ReplyWithSimpleString(ctx, indexName);
        RedisModule_ReplyWithSimpleString(ctx, "status");
        RedisModule_ReplyWithSimpleString(ctx, "loaded");
        RedisModule_ReplyWithSimpleString(ctx, "library_name");
        RedisModule_ReplyWithSimpleString(ctx, g_prefetch_lib.library_name ? g_prefetch_lib.library_name : "unknown");
        RedisModule_ReplyWithSimpleString(ctx, "library_path");
        RedisModule_ReplyWithSimpleString(ctx, g_prefetch_lib.library_path ? g_prefetch_lib.library_path : "unknown");
        RedisModule_ReplyWithSimpleString(ctx, "library_status");
        RedisModule_ReplyWithSimpleString(ctx, status_buffer);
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
    
    // Log the prefetch query
    RedisModule_Log(ctx, "notice", "PREFETCH CONFIG: index='%s', policy='%s'", indexName, policyName);
    
    // Parse optional parameters
    for (int i = 2; i < argc; i++) {
        const char *arg = RedisModule_StringPtrLen(argv[i], NULL);
        
        if (strcasecmp(arg, "PARAMS") == 0 && i + 1 < argc) {
            params = RedisModule_StringPtrLen(argv[i + 1], NULL);
            RedisModule_Log(ctx, "notice", "PREFETCH CONFIG: params='%s'", params);
            i++;
        }
    }
    
    // Skip index validation for now
    
    if (!g_prefetch_lib.is_loaded) {
        RedisModule_Log(ctx, "warning", "PREFETCH CONFIG: No library loaded");
        return RedisModule_ReplyWithError(ctx, "No prefetch library loaded");
    }
    
    RedisModule_Log(ctx, "notice", "PREFETCH CONFIG: Setting policy through shim layer");
    
    // Set the policy through the shim layer
    if (shimSetPolicy(policyName, params) != 0) {
        RedisModule_Log(ctx, "warning", "PREFETCH CONFIG: Failed to set policy");
        return RedisModule_ReplyWithError(ctx, "Failed to set prefetch policy");
    }
    
    RedisModule_Log(ctx, "notice", "PREFETCH CONFIG: Policy set successfully");
    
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
