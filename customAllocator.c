#include "customAllocator.h"
#include <unistd.h>
#include <string.h>
#include <stdio.h>
#include <stdbool.h>
#include <pthread.h>
#include <stdlib.h>

/*=============================================================================
 * Constants & Globals
 =============================================================================*/
#define NUM_REGIONS 8
#define REGION_SIZE 4096

Block* blockList = NULL; 

typedef struct {
    Block* list;
    pthread_mutex_t lock;
    void* start_addr;
} Region;

static Region regions[NUM_REGIONS];
static int next_region_idx = 0;

/*=============================================================================
 * Helper Functions (Internal Logic)
 =============================================================================*/

static size_t align(size_t size) {
    if (size == 0) return 0;
    return ALIGN_TO_MULT_OF_4(size);
}

static void report_oom() {
    fprintf(stderr, "<sbrk/brk error>: out of memory\n");
    exit(1);
}

static Block* find_best_fit(Block* head, size_t size) {
    Block* best = NULL;
    Block* curr = head;
    while (curr) {
        if (curr->free && curr->size >= size) {
            if (!best || curr->size < best->size) {
                best = curr;
            }
        }
        curr = curr->next;
    }
    return best;
}

static void coalesce(Block* head) {
    Block* curr = head;
    while (curr && curr->next) {
        if (curr->free && curr->next->free) {
            curr->size += sizeof(Block) + curr->next->size;
            curr->next = curr->next->next;
        } else {
            curr = curr->next;
        }
    }
}

/*=============================================================================
 * Part A - Single Threaded
 =============================================================================*/

void* customMalloc(size_t size) {
    if (size <= 0) return NULL;
    size = align(size);

    Block* found = find_best_fit(blockList, size);
    if (found) {
        found->free = false;
        return (void*)(found + 1);
    }

    size_t total_needed = size + sizeof(Block);
    Block* new_block = (Block*)sbrk(total_needed);
    if (new_block == SBRK_FAIL) report_oom();

    new_block->size = size;
    new_block->free = false;
    new_block->next = NULL;

    if (!blockList) {
        blockList = new_block;
    } else {
        Block* curr = blockList;
        while (curr->next) curr = curr->next;
        curr->next = new_block;
    }

    return (void*)(new_block + 1);
}

void customFree(void* ptr) {
    if (!ptr) {
        printf("<free error>: passed null pointer\n");
        return;
    }

    void* current_brk = sbrk(0);
    if (ptr >= current_brk || ptr < (void*)blockList) {
        printf("<free error>: passed non-heap pointer\n");
        return;
    }

    Block* block = (Block*)ptr - 1;
    block->free = true;
    coalesce(blockList);

    Block* curr = blockList;
    Block* prev = NULL;
    while (curr && curr->next) {
        prev = curr;
        curr = curr->next;
    }

    if (curr && curr->free) {
        if (prev) prev->next = NULL;
        else blockList = NULL;
        if (brk(curr) == -1) report_oom();
    }
}

void* customCalloc(size_t nmemb, size_t size) {
    size_t total = nmemb * size;
    void* ptr = customMalloc(total);
    if (ptr) memset(ptr, 0, total);
    return ptr;
}

void* customRealloc(void* ptr, size_t size) {
    if (!ptr) return customMalloc(size);
    
    void* current_brk = sbrk(0);
    if (ptr >= current_brk || ptr < (void*)blockList) {
        printf("<realloc error>: passed non-heap pointer\n");
        return NULL;
    }

    size = align(size);
    Block* block = (Block*)ptr - 1;
    
    if (size <= block->size) return ptr;

    void* new_ptr = customMalloc(size);
    if (new_ptr) {
        memcpy(new_ptr, ptr, block->size);
        customFree(ptr);
    }
    return new_ptr;
}

/*=============================================================================
 * Part B - Multi Threaded
 =============================================================================*/

void heapCreate() {
    for (int i = 0; i < NUM_REGIONS; i++) {
        void* addr = sbrk(REGION_SIZE);
        if (addr == SBRK_FAIL) report_oom();
        
        regions[i].start_addr = addr;
        regions[i].list = (Block*)addr;
        regions[i].list->size = REGION_SIZE - sizeof(Block);
        regions[i].list->free = true;
        regions[i].list->next = NULL;
        pthread_mutex_init(&regions[i].lock, NULL);
    }
}

void heapKill() {
    for (int i = 0; i < NUM_REGIONS; i++) {
        pthread_mutex_destroy(&regions[i].lock);
    }
}

void* customMTMalloc(size_t size) {
    if (size <= 0) return NULL;
    size = align(size);
    int start_idx = __sync_fetch_and_add(&next_region_idx, 1) % NUM_REGIONS;

    for (int i = 0; i < NUM_REGIONS; i++) {
        int idx = (start_idx + i) % NUM_REGIONS;
        pthread_mutex_lock(&regions[idx].lock);

        Block* found = find_best_fit(regions[idx].list, size);
        if (found) {
            found->free = false;
            pthread_mutex_unlock(&regions[idx].lock);
            return (void*)(found + 1);
        }
        pthread_mutex_unlock(&regions[idx].lock);
    }
    return NULL; 
}

void customMTFree(void* ptr) {
    if (!ptr) {
        printf("<free error>: passed null pointer\n");
        return;
    }

    for (int i = 0; i < NUM_REGIONS; i++) {
        if (ptr > regions[i].start_addr && ptr < (void*)((char*)regions[i].start_addr + REGION_SIZE)) {
            pthread_mutex_lock(&regions[i].lock);
            Block* block = (Block*)ptr - 1;
            block->free = true;
            coalesce(regions[i].list);
            pthread_mutex_unlock(&regions[i].lock);
            return;
        }
    }
    printf("<free error>: passed non-heap pointer\n");
}

void* customMTCalloc(size_t nmemb, size_t size) {
    size_t total = nmemb * size;
    void* ptr = customMTMalloc(total);
    if (ptr) memset(ptr, 0, total);
    return ptr;
}

void* customMTRealloc(void* ptr, size_t size) {
    if (!ptr) return customMTMalloc(size);
    size = align(size);
    
    size_t old_size = 0;
    bool found = false;
    for (int i = 0; i < NUM_REGIONS; i++) {
        if (ptr > regions[i].start_addr && ptr < (void*)((char*)regions[i].start_addr + REGION_SIZE)) {
            old_size = ((Block*)ptr - 1)->size;
            found = true;
            break;
        }
    }

    if (!found) {
        printf("<realloc error>: passed non-heap pointer\n");
        return NULL;
    }

    if (size <= old_size) return ptr;

    void* new_ptr = customMTMalloc(size);
    if (new_ptr) {
        memcpy(new_ptr, ptr, old_size);
        customMTFree(ptr);
    }
    return new_ptr;
}