# Dynamic Prefetcher Library System - Implementation Documentation

## Executive Summary

This document provides a comprehensive overview of the Dynamic Prefetcher Library System implemented for Redis with RediSearch and HNSW vector indexing. The system enables runtime loading and unloading of prefetcher libraries for optimizing HNSW query performance through intelligent data migration between memory tiers.

## Recent Development Timeline (September 2025)

Based on git commit history from RedisSearch and VectorSimilarity repositories:

### Today (September 3, 2025)
- **34fec44**: Updated VectorSimilarity submodule
- **b244749**: Fixed prefetch_commands - Major refactor removing command handler logic from RedisSearch layer
- **ea9528f**: [FIXME] Added logging function (VectorSimilarity - segfault issues identified)
- **bf6588f**: MKD thread can now be stopped properly for library unload/reload
- **14b3a03**: MKD now has worker ID as member for proper thread naming

### Recent Major Commits (2024-2025)
- **c995bee**: HNSWIndex gets total workers at object creation time
- **031cec3**: Added bridge between RediSearch thread pool and HNSW
- **ccd2e7a**: Added PREFETCH commands for loading/unloading shared libraries
- **16178ba**: Implemented MKD interface and wrappers for shared library compilation
- **8cb6fa7**: Added Prefetch Command Handler with MKD library management

## System Architecture

### 1. Modular Design Overview

```
┌─────────────────────────────────────────────────────────────────┐
│                      Redis + RediSearch                        │
├─────────────────────────────────────────────────────────────────┤
│  FT.PREFETCH Commands (prefetch_commands.c)                   │
│  ├─ LOAD    ├─ UNLOAD    ├─ RELOAD    ├─ STATUS    ├─ CONFIG   │
├─────────────────────────────────────────────────────────────────┤
│               C Bridge (hnsw_call_prefetch_command)             │
├─────────────────────────────────────────────────────────────────┤
│                    VectorSimilarity / HNSW                     │
│  ┌─────────────────────────────────────────────────────────┐   │
│  │           HNSWPrefetcherBridge                          │   │
│  │  ┌─────────────────────────────────────────────────┐   │   │
│  │  │         MKDLibraryHandler                       │   │   │
│  │  │  ┌─────────────────────────────────────────┐   │   │   │
│  │  │  │         MKD Shared Library              │   │   │   │
│  │  │  │  (Dynamically Loaded)                   │   │   │   │
│  │  │  └─────────────────────────────────────────┘   │   │   │
│  │  └─────────────────────────────────────────────────┘   │   │
│  └─────────────────────────────────────────────────────────┐   │
├─────────────────────────────────────────────────────────────────┤
│  Worker Threads (w00, w01, w02...)                             │
│  ├─ HNSWPrefetcher-w00  ├─ MKD-w00  ├─ Query Processing       │
└─────────────────────────────────────────────────────────────────┘
```

### 2. Key Components

#### A. Command Layer (Redis/RediSearch)
- **File**: `src/src/prefetch_commands.c`
- **Purpose**: Exposes FT.PREFETCH commands to Redis clients
- **Architecture**: Pure bridge - command logic moved to HNSW layer

#### B. HNSW Integration Layer (VectorSimilarity)
- **Files**: 
  - `HNSWPrefetcherBridge.hpp` - Main bridge to MKD system
  - `MKDLibraryHandler.hpp/cpp` - Dynamic library management
  - `MKDPrefetchCommandHandler.hpp/cpp` - Command processing
- **Purpose**: Manages prefetcher lifecycle and library integration

#### C. MKD Implementation (Dynamically Loaded)
- **Files**: `MKD/` directory with shared library components
- **Purpose**: Actual prefetching algorithms and memory migration

## Operational Steps for Library Management

### Prerequisites
Before using the dynamic prefetcher system, ensure you have:
1. A running Redis instance with RediSearch and vector indexing support
2. Access to the MKD shared library (libmkd.so)
3. Appropriate permissions for library loading and memory management

### Step 1: Connect to Redis Instance

```bash
# Connect to Redis instance (adjust host and port as needed)
<redis_installation_path>/src/redis-cli -c -h <host_address> -p <port_number>

# Example:
# /data/madhur/redis/src/redis-cli -c -h 127.0.0.1 -p 7001
```

Replace `<redis_installation_path>`, `<host_address>`, and `<port_number>` with your specific Redis configuration.

### Step 2: Library Loading Sequence

#### Initial Library Loading
The first step is to **LOAD** the prefetcher library to initialize all structures and threads:

```bash
# Load prefetcher library (adjust path to your library location)
FT.PREFETCH LOAD <index_name> <path_to_libmkd.so>

# Example:
# FT.PREFETCH LOAD idx /path/to/redis/modules/redisearch/src/deps/VectorSimilarity/src/VecSim/algorithms/hnsw/MKD/libmkd.so
```

**What happens during LOAD:**
- Shared library is loaded via dlopen()
- Function symbols are resolved
- MKD library initialization is called
- Prefetcher handles are created for each worker thread
- Prefetcher threads are spawned (MKD-w00, MKD-w01, etc.)
- Memory structures are initialized

#### Library Unloading
To remove the prefetcher from the system:

```bash
FT.PREFETCH UNLOAD <index_name>

# Example:
# FT.PREFETCH UNLOAD idx
```

**Critical: Lock Release Protocol**
During unload, the system must ensure:
1. All active queries complete or are safely interrupted
2. All locks held by Prefetcher threads are released
3. All locks held by MKD threads are released
4. Queue operations are drained and completed
5. Only then are prefetcher objects destroyed
6. Shared library is unloaded via dlclose()

#### Library Reloading
For updating the library or changing configuration:

```bash
FT.PREFETCH RELOAD <index_name> <path_to_new_libmkd.so>

# Example:
# FT.PREFETCH RELOAD idx /path/to/updated/libmkd.so
```

**Reload Process:**
1. **UNLOAD Phase**: Safely stop and destroy existing prefetcher
   - Stop all MKD threads gracefully
   - Release all held locks
   - Destroy prefetcher handles
   - Unload current shared library
2. **Memory Migration (Optional)**: Between unload and load phases
   ```bash
   # Optional: Migrate Redis memory to different NUMA node
   # This can be done while prefetcher is unloaded
   numactl --membind=<cxl_node_id> --pid=<redis_pid>
   ```
3. **LOAD Phase**: Initialize new prefetcher
   - Load new shared library
   - Initialize new structures and threads

### Index Name Considerations

The default index name used during vector traffic generation is `idx`. However, Redis supports multiple colocated indices with different names:

```bash
# Check existing indices
FT._LIST

# Status for specific index
FT.PREFETCH STATUS <specific_index_name>

# Examples with different index names:
# FT.PREFETCH LOAD vectors_index_1 /path/to/libmkd.so
# FT.PREFETCH LOAD embeddings_idx /path/to/libmkd.so
```

**Multi-Index Support:**
- Each vector index can have its own prefetcher library loaded independently
- Different indices can use different prefetcher implementations
- Prefetcher threads are created per-index, per-worker (e.g., MKD-idx1-w00, MKD-idx2-w00)
- Index names must match exactly between LOAD/UNLOAD/RELOAD operations
- Default traffic generator creates index named `idx` by default
- Confirm actual index names in your deployment before operations

### Memory Migration Between Operations

When reloading libraries, you can perform memory tier migrations:

```bash
# Before reload - check current memory binding
numactl --show

# Perform reload
FT.PREFETCH UNLOAD idx

# During unloaded state - migrate memory to CXL/slow tier
numactl --membind=<cxl_nodes> --pid=<redis_process_id>

# Load new library
FT.PREFETCH LOAD idx <path_to_library>

# Verify memory migration
numactl --show
```

### Verification and Monitoring

After each operation, verify the state:

```bash
# Check prefetcher status
FT.PREFETCH STATUS <index_name>

# Check Redis logs for operation details
# Look for PREFETCH operation logs

# Monitor active threads (external shell)
ps -eLf | grep redis | grep -E "(MKD|Prefetcher)"
```

### Troubleshooting Common Issues

#### Issue: Library Load Fails
```bash
# Check library path exists and is accessible
ls -la <path_to_libmkd.so>

# Check library dependencies
ldd <path_to_libmkd.so>

# Verify Redis has appropriate permissions
# Check Redis logs for detailed error messages
```

#### Issue: Threads Not Created
```bash
# Verify thread creation in system
ps -eLf | grep -E "MKD.*w[0-9]+"

# Check for resource limits
ulimit -a

# Monitor Redis resource usage
cat /proc/<redis_pid>/status | grep -E "(Threads|VmSize)"
```

#### Issue: Unload Hangs
```bash
# Check for stuck locks or active queries
# May require Redis restart in extreme cases
# Check Redis logs for shutdown sequence details

# Force kill MKD threads if necessary (last resort)
pkill -f "MKD-w[0-9]+"
```

#### Issue: Memory Migration Fails
```bash
# Check NUMA topology
numactl --hardware

# Verify CXL nodes are available
ls /sys/devices/system/node/

# Check process memory binding
numactl --show --pid=<redis_pid>
```

## Command Interface

### FT.PREFETCH Command Structure

```bash
FT.PREFETCH <subcommand> <index> [arguments...]
```

### Available Subcommands

#### 1. LOAD - Load Prefetcher Library
```bash
FT.PREFETCH LOAD <index> <library_path> [NAME <library_name>] [CONFIG <config_params>]
```

**Parameters:**
- `index`: Name of the vector index
- `library_path`: Path to the shared library (.so file)  
- `library_name` (optional): Human-readable name for the library
- `config_params` (optional): Configuration parameters for the library

**Example:**
```bash
FT.PREFETCH LOAD myindex /usr/local/lib/libmkd.so NAME advanced_prefetch CONFIG "cache_size=1024,threshold=0.8"
```

**Response:**
```
1) "status"
2) "loaded" 
3) "library"
4) "advanced_prefetch"
5) "path"  
6) "/usr/local/lib/libmkd.so"
```

#### 2. UNLOAD - Unload Prefetcher Library
```bash
FT.PREFETCH UNLOAD <index>
```

**Example:**
```bash
FT.PREFETCH UNLOAD myindex
```

**Response:**
```
1) "status"
2) "unloaded"
```

#### 3. RELOAD - Reload Prefetcher Library
```bash
FT.PREFETCH RELOAD <index> <library_path> [NAME <library_name>] [CONFIG <config_params>]
```

**Purpose**: Unloads current library and loads new one atomically

#### 4. STATUS - Get Prefetcher Status
```bash
FT.PREFETCH STATUS <index>
```

**Response (loaded):**
```
1) "index"
2) "myindex"
3) "status" 
4) "loaded"
```

**Response (not loaded):**
```
1) "index" 
2) "myindex"
3) "status"
4) "error_or_not_loaded"
```

#### 5. CONFIG - Configure Prefetch Policy
```bash
FT.PREFETCH CONFIG <index> <policy_name> [PARAMS <parameters>]
```

**Example:**
```bash
FT.PREFETCH CONFIG myindex aggressive_prefetch PARAMS "lookahead=10,batch_size=64"
```

### Safety Considerations and Best Practices

#### Lock Release Protocol Details
The system implements a multi-phase shutdown to ensure safe resource cleanup:

1. **Query Completion Phase**: 
   - Wait for active queries to complete naturally
   - Set shutdown flags to prevent new prefetch requests
   - Allow in-flight requests to drain from queues

2. **Thread Synchronization Phase**:
   - Signal MKD threads to stop via boolean flags
   - Wait for threads to acknowledge stop signal
   - Ensure all SPSC queues are empty

3. **Lock Release Phase**:
   - Release candidate set locks (shared_mutex per worker)
   - Release library handler mutexes
   - Release any NUMA topology locks held by MKD

4. **Resource Cleanup Phase**:
   - Destroy prefetcher handles
   - Close shared library handle (dlclose)
   - Free allocated memory structures

#### Error Recovery
If library operations fail:

```bash
# Check for partial load states
FT.PREFETCH STATUS idx

# Force cleanup if needed (Redis restart may be required)
# Log analysis:
# grep "PREFETCH" /path/to/redis.log
```

#### Performance Considerations
- **Loading**: Can cause brief query latency spike during thread creation
- **Unloading**: Safer during low query traffic periods
- **Reloading**: Combines both load and unload latency impacts
- **Memory Migration**: Can cause significant latency during migration

#### Recommended Sequence for Production
1. Monitor current query load
2. Wait for low-traffic period
3. Execute UNLOAD during maintenance window
4. Perform memory migration if needed
5. Execute LOAD with new library
6. Verify operation with STATUS command
7. Monitor performance metrics post-reload

## Implementation Flow

### 1. Command Processing Flow

```
┌─────────────────┐    ┌──────────────────────┐    ┌─────────────────────┐
│   Redis Client  │───▶│  FT.PREFETCH LOAD    │───▶│  prefetch_commands  │
└─────────────────┘    └──────────────────────┘    └─────────────────────┘
                                    │
                                    ▼
┌─────────────────────────────────────────────────────────────────────────┐
│                        Command Processing Steps                        │
├─────────────────────────────────────────────────────────────────────────┤
│  1. Parse command arguments (index, library_path, optional params)     │
│  2. Lookup IndexSpec by name                                           │
│  3. Find vector field in index schema                                  │
│  4. Open VecSimIndex (HNSW) for the vector field                      │
│  5. Call hnsw_call_prefetch_command() bridge function                  │
│  6. HNSW processes command through MKDPrefetchCommandHandler          │
│  7. Return success/error response to client                            │
└─────────────────────────────────────────────────────────────────────────┘
```

### 2. Library Loading Process

```
FT.PREFETCH LOAD
      │
      ▼
┌──────────────────────────────────────────────────────────┐
│              MKDLibraryHandler::loadLibrary()            │
├──────────────────────────────────────────────────────────┤
│  1. dlopen() - Load shared library                       │
│  2. dlsym() - Resolve function symbols:                  │
│     ├─ mkd_library_init                                  │
│     ├─ mkd_library_cleanup                               │
│     ├─ mkd_create_prefetcher                             │
│     ├─ mkd_destroy_prefetcher                            │
│     ├─ mkd_spawn_prefetcher_thread                       │
│     ├─ mkd_stop_prefetcher_thread                        │
│     ├─ mkd_push_prefetch_request                         │
│     └─ mkd_get_version                                   │
│  3. Call mkd_library_init()                              │
│  4. Create MKDPrefetcherHandle for each worker           │
│  5. Spawn prefetcher threads                             │
└──────────────────────────────────────────────────────────┘
```

### 3. Runtime Operation Flow

```
HNSW Query Processing
          │
          ▼
┌─────────────────────────────────────────────────────────┐
│              Worker Thread (w00, w01, w02...)          │
├─────────────────────────────────────────────────────────┤
│  1. Process vector query                                │  
│  2. Identify nodes to prefetch                          │
│  3. Create workerPrefetcherInterface struct             │
│  4. Push to HNSWPrefetcherBridge                        │
└─────────────────────────────────────────────────────────┘
          │
          ▼
┌─────────────────────────────────────────────────────────┐
│              HNSWPrefetcherBridge                       │
├─────────────────────────────────────────────────────────┤
│  1. Convert to MKDWorkerPrefetcherInterface             │
│  2. Call mkd_push_prefetch_request()                    │
└─────────────────────────────────────────────────────────┘
          │
          ▼  
┌─────────────────────────────────────────────────────────┐
│                 MKD Thread                              │
├─────────────────────────────────────────────────────────┤
│  1. Process prefetch requests                           │
│  2. Determine promotion/demotion strategy               │  
│  3. Execute memory tier migrations                      │
│  4. Use DSA/CPU for actual data movement                │
└─────────────────────────────────────────────────────────┘
```

## Key Data Structures

### 1. Worker-Prefetcher Interface Structures

#### A. `workerPrefetcherInterface` (MKD_shared.h)
```c
// Original interface used by HNSW internally
struct workerPrefetcherInterface {
    uint32_t queryNumber;           // Query identifier for debugging/tracking
    idType nodeID;                  // HNSW node ID to prefetch (unsigned int)
    void *elementsTags;             // Pointer to visited node tags array
    tag_t visitedTag;               // Current query's visited tag (unsigned short)
    bool blocking;                  // Whether insertion should block if queue full
    MigrationType migrationType;    // PROMOTION (1) or DEMOTION (0)
};
```

**Purpose**: Internal HNSW communication between worker threads and prefetcher threads within the same process.

#### B. `MKDWorkerPrefetcherInterface` (mkd_interface.h)  
```c
// MKD library interface - larger struct with 64-bit fields
typedef struct {
    uint32_t queryNumber;           // Query identifier (same as above)
    uint64_t nodeID;               // Node ID using 64-bit for cross-library compatibility
    void* elementsTags;            // Pointer to visited node tags array
    uint64_t visitedTag;           // Visited tag using 64-bit for cross-library compatibility
    bool blocking;                 // Whether insertion should block if queue full
    MKDMigrationType migrationType; // MKD_PROMOTION (1) or MKD_DEMOTION (0)
} MKDWorkerPrefetcherInterface;
```

**Purpose**: Cross-library communication between HNSW and dynamically loaded MKD shared libraries.

**Key Differences**:
- Uses 64-bit integers (`uint64_t`) for nodeID and visitedTag for broader compatibility
- Uses `MKDMigrationType` enum instead of `MigrationType` for namespace separation
- Designed for C ABI compatibility across shared library boundaries

**Conversion Process**: 
In `HNSWPrefetcherBridge::push()`, the internal `workerPrefetcherInterface` is converted to `MKDWorkerPrefetcherInterface`:
```cpp
MKDWorkerPrefetcherInterface mkdElement = {
    .queryNumber = element.queryNumber,
    .nodeID = static_cast<uint64_t>(element.nodeID),
    .elementsTags = element.elementsTags,
    .visitedTag = static_cast<uint64_t>(element.visitedTag),
    .blocking = element.blocking,
    .migrationType = static_cast<MKDMigrationType>(element.migrationType)
};
```

### 2. MKD Flags Union
```c
// Defined in MKD_shared.h - Encodes metadata in pointer low bits
union MKDFlags {
    struct {
        uint16_t migrationType : 1;   // 0=DEMOTION, 1=PROMOTION
        uint16_t blocking : 1;        // 0=non-blocking, 1=blocking
        uint16_t reserved : 10;       // Reserved for future extensions
        uint16_t pad : 4;            // High 4 bits always 0 for pointer compatibility
    } bits;
    uint16_t value;                  // Raw 16-bit value for manipulation
    
    constexpr MKDFlags() : value(0) {} // Initialize to all zeros
};
```

**Purpose**: Compact encoding of prefetch request metadata that can be embedded in pointer low bits (12-bit addressable space). Used for efficient communication with MKD threads.

### 3. Queue Structures

#### `SPSCQueue<T, Capacity>` (SPSCQueue.h)
```cpp
// Single Producer Single Consumer lock-free queue
template <typename T, size_t Capacity>
class SPSCQueue {
private:
    mutable std::atomic<size_t> head_;    // Producer writes here
    mutable std::atomic<size_t> tail_;    // Consumer reads from here  
    mutable std::vector<T> buffer_;       // Ring buffer storage
};
```

**Purpose**: High-performance lock-free communication between worker threads and their corresponding prefetcher threads. Used for `workerPrefetcherPromotionQueue` and `workerPrefetcherDemotionQueue`.

**Key Features**:
- Lock-free atomic operations for minimal latency
- Separate queues for promotion vs demotion requests
- Move semantics support for use in containers
- Template-based for type safety

### 4. MKD Index Callbacks Structure
```c
// Defined in mkd_interface.h - Function pointers for MKD to access HNSW data
typedef struct {
    // Get vector data by internal node ID
    const char* (*getDataByInternalId)(void* indexContext, uint64_t internalId);
    
    // Get graph connectivity data by internal node ID
    void* (*getGraphDataByInternalId)(void* indexContext, uint64_t internalId);
    
    // Get level-specific data (HNSW is hierarchical)
    void* (*getElementLevelData)(void* indexContext, void* elementGraphData, size_t level);
    
    // Check if node is currently being processed (avoid races)
    bool (*isInProcess)(void* indexContext, uint64_t internalId);
    
    // Get total number of nodes in index
    size_t (*indexSize)(void* indexContext);
    
    // Get file path for node dumps (debugging/analysis)
    const char* (*getNodesDumpFilePath)(void* indexContext);
} MKDIndexCallbacks;
```

**Purpose**: Provides MKD shared library with safe, controlled access to HNSW internal data structures without exposing implementation details.

### 5. MKD Configuration Structure  
```c
// Defined in mkd_interface.h - Configuration for memory tier management
typedef struct {
    int* dramNodeList;              // Array of DRAM NUMA node IDs
    size_t dramNodeListSize;        // Number of DRAM nodes
    int* cxlNodeList;              // Array of CXL/slow tier NUMA node IDs  
    size_t cxlNodeListSize;        // Number of CXL nodes
    int workerTID;                 // Worker thread ID for debugging
    const char* nodesDumpFilePath;  // Path for debug output
} MKDConfig;
```

**Purpose**: Configures memory tier topology and debugging options for MKD prefetcher. Separates fast (DRAM) and slow (CXL) memory tiers for intelligent migration decisions.

### 6. Thread Organization Structure
```
Redis Process
├─ Worker Thread w00
│  ├─ HNSW Query Processing
│  ├─ HNSWPrefetcher-w00 Thread
│  └─ MKD-w00 Thread
├─ Worker Thread w01  
│  ├─ HNSW Query Processing
│  ├─ HNSWPrefetcher-w01 Thread
│  └─ MKD-w01 Thread
└─ Worker Thread w02
   ├─ HNSW Query Processing
   ├─ HNSWPrefetcher-w02 Thread
   └─ MKD-w02 Thread
```

## Library Management

### Dynamic Loading Architecture

1. **Library Discovery**: Default search paths with fallback options
   ```cpp
   const char* const DEFAULT_LIBRARY_PATHS[] = {
       "./MKD/libmkd.so",
       "./libmkd.so", 
       "/usr/local/lib/libmkd.so",
       "libmkd.so",
       nullptr
   };
   ```

2. **Symbol Resolution**: All required functions loaded via dlsym()
   ```cpp
   typedef int (*InitFunc)(void);
   typedef void (*CleanupFunc)(void);  
   typedef MKDPrefetcherHandle* (*CreatePrefetcherFunc)(...);
   typedef void (*DestroyPrefetcherFunc)(MKDPrefetcherHandle*);
   typedef int (*SpawnThreadFunc)(MKDPrefetcherHandle*, const char*);
   typedef int (*StopThreadFunc)(MKDPrefetcherHandle*);
   typedef bool (*PushRequestFunc)(MKDPrefetcherHandle*, const MKDWorkerPrefetcherInterface*);
   ```

3. **Thread Lifecycle Management**:
   - Library load: Spawn MKD threads for each worker
   - Library unload: Stop threads gracefully using boolean flags
   - Library reload: Stop + Start sequence

## Logging and Monitoring

### 1. Redis Log Integration
All PREFETCH operations are logged to Redis log with detailed information:

```
PREFETCH LOAD: index='myindex', library_path='/usr/local/lib/libmkd.so', library_name='advanced'
PREFETCH CONFIG: index='myindex', policy='aggressive', params='threshold=0.8'  
PREFETCH STATUS: index='myindex'
PREFETCH UNLOAD: index='myindex'
```

### 2. Thread-Specific Logging
- Each worker thread gets its own log file: `log_thread_<TYPE>_<TID>.txt`
- Types: Worker, Prefetcher, MKD
- **Current Issue**: Logging from non-worker threads causes segfaults

### 3. Performance Metrics
```cpp
// Per-worker arrays (indexed by worker ID)
// These are now member variables of HNSWIndex class instead of thread-local variables
mutable std::vector<uint64_t> perWorkerWPTotalPromotionRequests;
mutable std::vector<uint64_t> perWorkerWPDroppedPromotionRequests;
mutable std::vector<uint64_t> perWorkerWPTotalDemotionRequests;
mutable std::vector<uint64_t> perWorkerWPDroppedDemotionRequests;
mutable std::vector<bool> perWorkerWarmupDone;
mutable std::vector<uint64_t> perWorkerNumberOfQueries;

// Access pattern: perWorkerArray[hnsw_get_worker_id()]++
// Example usage in code:
perWorkerWPTotalPromotionRequests[hnsw_get_worker_id()]++;
perWorkerNumberOfQueries[hnsw_get_worker_id()]++;
```

## TODO Items

### Critical Structural Improvements

#### 1. FT.PREFETCH Command for Data Pinning (NON-CRITICAL)
**Current Issue**: Metadata pinning behavior is currently defined in Config header and triggered automatically by the first query seen by the topKQuery function in hnsw.h. This approach:
- Uses blocking calls from MKD prefetcher library to ensure migration requests are not dropped
- Triggers pinning sequence automatically during the first query, which may not be optimal timing
- Couples data pinning behavior with query processing flow

**Desired Solution**: Implement a dedicated FT.PREFETCH command that explicitly calls an HNSW function to pin data to the appropriate memory location (DRAM or CXL). This would:
- Provide explicit control over when metadata/vector data pinning occurs
- Decouple pinning operations from query processing
- Allow administrators to choose optimal timing for memory tier migrations
- Enable pinning operations during maintenance windows or low-traffic periods

**Proposed Implementation**:
- Add new FT.PREFETCH PIN subcommand (e.g., `FT.PREFETCH PIN <index> <data_type> <tier>`)
- Create corresponding HNSW function to handle explicit pinning requests
- Remove automatic pinning from topKQuery function
- Support pinning of different data types (metadata, vector data) to different memory tiers

#### 2. Invert Prefetch Control Flow: Worker-Push to Prefetcher-Pull (CRITICAL)
**Current Architecture Problem**:
Currently, the worker thread is responsible for pushing prefetch hints to the prefetcher. This creates several issues:
- **Policy Logic in Core Redis**: Prefetch policy decisions are embedded in the worker thread code (skipping first few candidate set elements, selecting next few elements)
- **Limited Policy Flexibility**: The prefetcher becomes a passive consumer, unable to make intelligent decisions about what to prefetch
- **Tight Coupling**: Core Redis query processing is directly involved in prefetch decisions

**Current Flow**:
```
Worker Thread Query Processing
├─ Build candidate set during HNSW traversal
├─ Skip first N elements (hardcoded policy)
├─ Take next M elements (hardcoded policy)  
├─ Create workerPrefetcherInterface structs
├─ Push to prefetcher via HNSWPrefetcherBridge
└─ Continue query processing
```

**Desired Architecture**:
The prefetcher should be the master, pulling data from worker's candidate set when needed:
```
Worker Thread Query Processing                    Prefetcher Thread (Master)
├─ Build candidate set during traversal          ├─ Monitor active queries
├─ Lock candidate set access                  ←──┤ Request candidate set access
├─ Allow prefetcher read access                  ├─ Analyze candidate set contents
├─ Wait for prefetcher completion                ├─ Apply intelligent prefetch policies
├─ Unlock candidate set access                  ├─ Select optimal prefetch targets
└─ Continue query processing                     └─ Release candidate set access
```

**Required Interface Changes**:

1. **New Candidate Set Access Interface**:
```c
// New functions needed in MKDIndexCallbacks
typedef struct {
    // Existing callbacks...
    
    // NEW: Candidate set access functions
    int (*lockCandidateSet)(void* indexContext, uint32_t queryId, int workerId);
    void (*unlockCandidateSet)(void* indexContext, uint32_t queryId, int workerId);
    size_t (*getCandidateSetSize)(void* indexContext, uint32_t queryId, int workerId);
    uint64_t (*getCandidateAtIndex)(void* indexContext, uint32_t queryId, int workerId, size_t index);
    float (*getCandidateDistanceAtIndex)(void* indexContext, uint32_t queryId, int workerId, size_t index);
    bool (*isCandidateSetActive)(void* indexContext, uint32_t queryId, int workerId);
} MKDIndexCallbacks;
```

2. **New Query State Notification Interface**:
```c
// New structure for query lifecycle events
typedef struct {
    uint32_t queryId;           // Unique query identifier
    int workerId;               // Worker thread ID processing the query
    uint64_t queryVector;       // Pointer to query vector (for analysis)
    size_t k;                   // Number of results requested
    uint32_t queryStartTime;    // Timestamp when query started
    bool isActive;              // Whether query is still processing
} MKDQueryState;

// New callback for query lifecycle management
typedef void (*QueryStateChangeFunc)(MKDPrefetcherHandle*, const MKDQueryState*);
```

3. **Modified Prefetcher Interface**:
```c
// Remove push-based interface, add pull-based monitoring
// REMOVE: mkd_push_prefetch_request()
// ADD: New functions for query monitoring

// Start monitoring a query's candidate set
int mkd_start_query_monitoring(MKDPrefetcherHandle* handle, const MKDQueryState* queryState);

// Stop monitoring a query (query completed)
int mkd_stop_query_monitoring(MKDPrefetcherHandle* handle, uint32_t queryId, int workerId);

// Notify prefetcher of candidate set changes
int mkd_notify_candidate_set_update(MKDPrefetcherHandle* handle, uint32_t queryId, int workerId);
```

**Required HNSW Changes**:

1. **Per-Worker Candidate Set Exposure**:
```cpp
// In HNSWIndex class - expose candidate sets
template <typename DataType, typename DistType>
class HNSWIndex {
private:
    // NEW: Per-worker candidate set locks
    mutable std::vector<std::shared_mutex> candidateSetMutexes;
    mutable std::vector<bool> candidateSetActiveFlags;
    
public:
    // NEW: Candidate set access methods
    int lockCandidateSet(uint32_t queryId, int workerId) const;
    void unlockCandidateSet(uint32_t queryId, int workerId) const;
    size_t getCandidateSetSize(uint32_t queryId, int workerId) const;
    idType getCandidateAtIndex(uint32_t queryId, int workerId, size_t index) const;
    DistType getCandidateDistanceAtIndex(uint32_t queryId, int workerId, size_t index) const;
    bool isCandidateSetActive(uint32_t queryId, int workerId) const;
    
    // NEW: Query lifecycle management
    void notifyQueryStart(uint32_t queryId, int workerId, const void* queryVector, size_t k);
    void notifyQueryEnd(uint32_t queryId, int workerId);
};
```

2. **Modified Query Processing**:
```cpp
// In topKQuery method
template <typename DataType, typename DistType>
VecSimQueryReply* HNSWIndex<DataType, DistType>::topKQuery(...) {
    uint32_t queryId = generateQueryId();
    int workerId = hnsw_get_worker_id();
    
    // Notify prefetcher of query start
    notifyQueryStart(queryId, workerId, query_data, k);
    
    // Build candidate set as usual
    candidatesMaxHeap<DistType> candidates;
    
    // NEW: Instead of pushing prefetch hints, just update candidate set
    // and notify prefetcher of changes
    while (/* HNSW traversal */) {
        candidates.emplace(distance, nodeId);
        
        // Periodically notify prefetcher of candidate set updates
        if (candidates.size() % PREFETCH_NOTIFICATION_BATCH == 0) {
            notifyPrefetcherCandidateSetUpdate(queryId, workerId);
        }
    }
    
    // Notify prefetcher of query completion
    notifyQueryEnd(queryId, workerId);
    
    return results;
}
```

**Required Bridge Changes**:

1. **HNSWPrefetcherBridge Modifications**:
```cpp
// Remove push-based methods, add pull-based monitoring
class HNSWPrefetcherBridge {
public:
    // REMOVE: bool push(const workerPrefetcherInterface& element);
    
    // NEW: Query monitoring methods
    void startQueryMonitoring(uint32_t queryId, int workerId, const void* queryVector, size_t k);
    void stopQueryMonitoring(uint32_t queryId, int workerId);
    void notifyCandidateSetUpdate(uint32_t queryId, int workerId);

private:
    // NEW: Track active queries
    std::unordered_map<std::pair<uint32_t, int>, MKDQueryState> activeQueries;
    std::mutex activeQueriesMutex;
};
```

**Synchronization Strategy**:

1. **Lock-Based Coordination**:
```cpp
// Worker thread synchronization points
void HNSWIndex::candidateSetUpdatePoint(uint32_t queryId, int workerId) {
    // Allow prefetcher to analyze candidate set if needed
    std::shared_lock<std::shared_mutex> lock(candidateSetMutexes[workerId]);
    
    // Brief pause to allow prefetcher access
    // Prefetcher can acquire exclusive lock to read candidate set
    
    // Continue with query processing
}
```

2. **Performance Considerations**:
- Use reader-writer locks to minimize worker thread blocking
- Prefetcher should acquire locks briefly and release quickly
- Batch candidate set analysis to reduce lock frequency
- Consider lock-free circular buffers for high-frequency updates

**Benefits of New Architecture**:

1. **Policy Separation**: All prefetch logic moves to the MKD library
2. **Intelligence**: Prefetcher can analyze entire candidate set, not just worker-selected elements
3. **Adaptivity**: Prefetcher can adjust behavior based on query patterns, system state
4. **Modularity**: Core Redis/HNSW completely decoupled from prefetch policies
5. **Performance**: Prefetcher can make optimal decisions about what, when, and how much to prefetch

**Implementation Phases**:

1. **Phase 1**: Add candidate set access interfaces and locks
2. **Phase 2**: Implement query lifecycle notifications  
3. **Phase 3**: Remove existing push-based prefetch code
4. **Phase 4**: Update MKD library to use pull-based access
5. **Phase 5**: Performance tuning and optimization

#### 2. Consolidate Interface Structures (HIGH PRIORITY)
**Issue**: Currently using two nearly identical interface structures:
- `workerPrefetcherInterface` (internal HNSW) 
- `MKDWorkerPrefetcherInterface` (MKD library)

**Problem**: 
- Redundant structure definitions
- Manual conversion overhead in `HNSWPrefetcherBridge::push()`
- Potential for sync issues between the two structures

**Solution**: 
- Adopt `MKDWorkerPrefetcherInterface` as the single interface (it's the larger, more compatible struct)
- Remove `workerPrefetcherInterface` entirely
- Update all HNSW internal code to use the MKD interface directly
- Eliminate conversion code in HNSWPrefetcherBridge

**Benefits**:
- Reduced code complexity and maintenance burden
- Eliminates conversion overhead on hot paths
- Single source of truth for interface definition
- Better cross-library compatibility from the start

### Development and Debugging

#### 2. Fix Logging Segfaults (CRITICAL)
- **Issue**: Logging from non-worker threads causes segmentation faults
- **Priority**: Critical - blocks debugging and monitoring

#### 3. Per-Thread Log File Creation  
- **Issue**: Only single log file created instead of per-thread logs
- **Impact**: Difficult debugging in multi-threaded scenarios

#### 4. Enhanced STATUS and CONFIG Command Support (HIGH PRIORITY)
- **Issue**: STATUS and CONFIG commands currently implemented as placeholders
- **Opportunity**: Can provide significant debugging value for development and production
- **STATUS Command Enhancements Needed**:
  - Thread status reporting (running/stopped/error states)
  - Real-time queue occupancy levels (promotion/demotion queues)
  - Live statistics (requests, drops, processing rates)
  - MKD thread health and memory tier operation status
  - Per-query counters and current processing state
  - Memory usage and NUMA node binding information
- **CONFIG Command Enhancements Needed**:
  - Runtime adjustment of delay parameters (delay_us, max_delay_us)
  - Queue size monitoring and alerting thresholds
  - Dynamic NUMA node configuration updates
  - Logging level and output path modifications
  - Prefetch policy parameter tuning without library reload
  - Performance monitoring interval adjustments
- **Benefits**: Would enable real-time system monitoring, performance tuning, and issue diagnosis without Redis restarts

#### 5. DSA Integration Stability
- **Issue**: DSA (Data Streaming Accelerator) initialization failures
- **Impact**: Falls back to CPU-based memory migration, reducing performance

### Performance and Scalability

#### 5. Queue Operation Optimization
- Reduce overhead in prefetch request processing pipeline
- Consider batch operations to amortize per-request costs
- Profile queue contention under high load

#### 6. Enhanced Error Recovery
- Better error codes and granular failure reporting
- Graceful degradation when prefetching libraries fail to load
- Automatic retry mechanisms for transient failures

## Current Issues and FIXME Items

## Current Implementation Issues (FIXME)

### 1. Logging Segfaults (CRITICAL)
- **Issue**: Logging from non-worker threads causes segmentation faults
- **Impact**: Limited debugging capability
- **Status**: Identified in commit ea9528f

### 2. Single Log File Creation
- **Issue**: Only one log file created instead of per-thread logs
- **Impact**: Difficult thread-specific debugging

### 3. DSA Integration Issues  
- **Issue**: DSA (Data Streaming Accelerator) initialization failures
- **Impact**: Falls back to CPU-based memory migration
- **Status**: Retry logic removed to prevent hangs

## Future Development Areas

### 1. Enhanced Error Handling
- Better error codes and messages
- Recovery mechanisms for library loading failures
- Graceful degradation when prefetching unavailable

### 2. Performance Optimization  
- Reduce overhead of prefetch request processing
- Optimize queue operations between worker and prefetcher threads
- Implement more sophisticated prefetch policies

### 3. Configuration Management
- Runtime configuration updates without reload
- Per-index configuration persistence
- Configuration validation and constraints

### 4. Monitoring and Observability
- Real-time metrics via Redis INFO command
- Performance dashboards integration  
- Alerting on prefetch failures

## Development Guidelines

### 1. Adding New Commands
1. Add subcommand handler in `prefetch_commands.c`  
2. Implement corresponding handler in `MKDPrefetchCommandHandler.cpp`
3. Update library interface if needed
4. Add comprehensive logging
5. Write tests

### 2. Library Development
1. Implement required MKD interface functions
2. Handle thread lifecycle properly
3. Provide meaningful version and status information
4. Test with various failure scenarios

### 3. Performance Considerations
- Minimize allocations on hot paths
- Use lock-free data structures where possible
- Batch operations to reduce context switches
- Profile memory access patterns

## Conclusion

The Dynamic Prefetcher Library System provides a robust, modular architecture for implementing intelligent prefetching strategies in Redis HNSW vector indexes. The system supports runtime library management, comprehensive logging, and clean separation of concerns between Redis, HNSW, and prefetch implementations.

The recent commits show active development focusing on proper thread management, logging improvements, and command handling refinements. While some issues remain (particularly around logging), the core functionality is complete and tested.

This architecture enables research and development of advanced prefetching algorithms without requiring Redis or HNSW core modifications, making it an excellent platform for memory tier optimization research.

Branches to use: 
- redis: Main, tag 8.2.0 GA
- redisearch: main
- VectorSimilarity: tiering branch has dynamic library loading and unloading, customMM has custom memory management but without dynamic library loading