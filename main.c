#include <stdio.h>
#include <assert.h>
#include <string.h>
#include "customAllocator.h"

int main() {
    printf("--- Starting Tests ---\n");

    printf("Testing Part A...\n");
    void* p1 = customMalloc(5); 
    assert(p1 != NULL);
    
    int* p2 = (int*)customCalloc(10, sizeof(int));
    for(int i = 0; i < 10; i++) {
        assert(p2[i] == 0); 
    }
    
    customFree(p1);
    customFree(p2);
    
    printf("Testing Part B Setup...\n");
    heapCreate(); 
    
    void* mt_p1 = customMTMalloc(100);
    assert(mt_p1 != NULL);
    
    customMTFree(mt_p1);
    heapKill(); 

    printf("\n--- All basic tests passed! ---\n");
    return 0;
}