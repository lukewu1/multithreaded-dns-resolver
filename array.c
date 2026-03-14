#include "array.h"
#include <string.h>
#include <semaphore.h>
#include <stdio.h>
#include <stdlib.h>

sem_t put_sem, get_sem;
pthread_mutex_t put, get;

// Max length 16

int  array_init(array *s){
    sem_init(&put_sem, 0, ARRAY_SIZE);
    sem_init(&get_sem, 0, 0);
    s->put_pos = 0;
    s->get_pos = 0;
    for(int i = 0; i < ARRAY_SIZE; i++){
         s->array[i] = malloc(sizeof(char) * 16);
    }
    return 0;
}

int  array_put (array *s, char *hostname){
    sem_wait(&put_sem);

    pthread_mutex_lock(&put);
    strncpy(s->array[s->put_pos], hostname, 16);
    s->put_pos = (s->put_pos + 1) % ARRAY_SIZE;
    pthread_mutex_unlock(&put);

    sem_post(&get_sem);
    return 0;
}

int  array_get (array *s, char **hostname){
    sem_wait(&get_sem);

    pthread_mutex_lock(&get);
    *hostname = s->array[s->get_pos];
    s->get_pos = (s->get_pos + 1) % ARRAY_SIZE;
    pthread_mutex_unlock(&get);

    sem_post(&put_sem);
    return 0;
}

void array_free(array *s){
    for(int i = 0; i < ARRAY_SIZE; i++){
        free(s->array[i]);
    }
    pthread_mutex_destroy(&put);
    pthread_mutex_destroy(&get);
    // sem_destroy(&put_sem);
    // sem_destroy(&get_sem);
}