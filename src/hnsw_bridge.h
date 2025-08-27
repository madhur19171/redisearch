/*
 * Copyright (c) 2006-Present, Redis Ltd.
 * All rights reserved.
 *
 * Licensed under your choice of the Redis Source Available License 2.0
 * (RSALv2); or (b) the Server Side Public License v1 (SSPLv1); or (c) the
 * GNU Affero General Public License v3 (AGPLv3).
*/

#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Thread-local variables for HNSW worker information */
extern __thread int hnsw_worker_thread_id;
extern __thread size_t hnsw_total_worker_threads;

/* Called by each worker thread during initialization */
void hnsw_init_thread_locals(int worker_id, size_t total_workers);

/* Functions to get current worker info (can be called from HNSW) */
int hnsw_get_worker_id(void);
size_t hnsw_get_total_workers(void);

#ifdef __cplusplus
}
#endif
