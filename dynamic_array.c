#include "dynamic_array.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>


// Create a new DynamicArray with given initial capacity
DynamicArray* da_create(size_t init_capacity) {
    DynamicArray* da = malloc(sizeof(DynamicArray));
    if(da == NULL) {
        perror("malloc");
        exit(-1);
    }
    da->data = malloc(init_capacity*sizeof(char*));
    if(da->data == NULL) {
        free(da);
        perror("malloc");
        exit(-1);
    }
    da->size = 0;
    da->capacity = init_capacity;
    return da;

}

// Add element to Dynamic Array at the end. Handles resizing if necessary
void da_put(DynamicArray *da, const char* val) {

    if(da->size == da->capacity) {
        size_t newCapacity = da->capacity * 2;
        char** newData = realloc(da->data, newCapacity * sizeof(char*));

        if(newData == NULL) {
            perror("realloc");
            exit(-1);
        }
        da->data = newData;
        da->capacity = newCapacity;
    }
    da->data[da->size] = strdup(val);
    if(da->data[da->size] == NULL) {
        perror("strdup");
        exit(-1);
    }
    da->size++;

}

// Get element at an index (NULL if not found)
char *da_get(DynamicArray *da, const size_t ind) {
    if(!da || ind >= da->size) {
        return NULL;
    }
    return da->data[ind];
}

// Delete Element at an index (handles packing)
void da_delete(DynamicArray *da, const size_t ind) {
    if(!da || ind >= da->size){
        return;
    }

    free(da->data[ind]);
    for(size_t i = ind; i < da->size - 1; i++) {
        da->data[i] = da->data[i+1];
    }
    da->size--;

}

// Print Elements line after line
void da_print(DynamicArray *da) {
    if(!da) {
        return;
    }
    for(size_t i = 0; i < da->size; i++) {
        printf("%s",da->data[i]);
    }
    fflush(stdout);
}

// Free whole DynamicArray
void da_free(DynamicArray *da) {
    if(!da) {
        return;
    }
    for(size_t i = 0; i < da->size; i++) {
        free(da->data[i]);
    }
    free(da->data);
    free(da);
}
