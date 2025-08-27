/*
 * Copyright (c) 2006-Present, Redis Ltd.
 * All rights reserved.
 *
 * Licensed under your choice of the Redis Source Available License 2.0
 * (RSALv2); or (b) the Server Side Public License v1 (SSPLv1); or (c) the
 * GNU Affero General Public License v3 (AGPLv3).
*/

#include "hnsw_bridge.h"
#include <stdio.h>

/* Thread-local variables for HNSW worker information */
__thread int hnsw_worker_thread_id = -1;          /* -1 indicates uninitialized */
__thread size_t hnsw_total_worker_threads = 0;    /* 0 indicates uninitialized */

/* Called by each worker thread during initialization */
void hnsw_init_thread_locals(int worker_id, size_t total_workers) {
    hnsw_worker_thread_id = worker_id;
    hnsw_total_worker_threads = total_workers;
    
    /* Log for debugging */
    printf("HNSW: Initialized worker thread %d of %zu\n", worker_id, total_workers);
}

/* Function to get current worker ID (can be called from HNSW) */
int hnsw_get_worker_id(void) {
    return hnsw_worker_thread_id;
}

/* Function to get total worker count (can be called from HNSW) */
size_t hnsw_get_total_workers(void) {
    return hnsw_total_worker_threads;
}
