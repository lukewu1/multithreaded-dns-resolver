#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/time.h>
#include <pthread.h>
#include <semaphore.h>

#define ARRAY_SIZE 8
#define MAX_INPUT_FILES 100
#define MAX_REQUESTER_THREADS 10
#define MAX_RESOLVER_THREADS 10
#define MAX_NAME_LENGTH 30
#define MAX_IP_LENGTH INET6_ADDRSTRLEN

pthread_mutex_t requester_lock, resolver_lock, file_lock, resolved_count_lock;
sem_t requester_sem, resolver_sem;
char **global_input_files;
char *global_serviced_logs;
char *global_resolved_logs;
int file_index = 0;
int global_num_files = 0;
int resolved_count = 0;
int requesters_done = 0;
int global_total_hostnames = 0;

typedef struct {
    char *array[ARRAY_SIZE];                
    int requester_pos;                                
    int resolver_pos;
    int num_elements;
} array;

int array_init(array *s){
    sem_init(&requester_sem, 0, ARRAY_SIZE);
    sem_init(&resolver_sem, 0, 0);
    for(int i = 0; i < ARRAY_SIZE; i++){
         s->array[i] = malloc(sizeof(char) * MAX_NAME_LENGTH);
    }
    s->requester_pos = 0;
    s->resolver_pos = 0;
    s->num_elements = 0;
    return 0;
}

void array_free(array *s){
    for(int i = 0; i < ARRAY_SIZE; i++){
        free(s->array[i]);
    }
    pthread_mutex_destroy(&requester_lock);
    pthread_mutex_destroy(&resolver_lock);
    pthread_mutex_destroy(&file_lock);
    pthread_mutex_destroy(&resolved_count_lock);
    sem_destroy(&requester_sem);
    sem_destroy(&resolver_sem);
}

void* array_requester(void *arg){
    int num_serviced = 0;
    pthread_t pid = pthread_self();
    array *s = arg;
    struct timeval t0, t1;
    gettimeofday(&t0, NULL);
    FILE *out = fopen(global_serviced_logs, "a");
    if(!out){
        perror("Failed to open service log");
        return NULL;
    }
    while(1){
        pthread_mutex_lock(&file_lock);
        if(file_index >= global_num_files){
            //No more files
            //fprintf(stderr, "No more files");
            pthread_mutex_unlock(&file_lock);
            break;
        }
        int curr_index = file_index;
        file_index += 1;
        pthread_mutex_unlock(&file_lock);
        FILE *in = fopen(global_input_files[curr_index], "r");
        if(!in){
            perror("Failed to open file\n");
            continue;
        }
        char line[MAX_NAME_LENGTH];
        while(fgets(line, sizeof line, in)) {
            sem_wait(&requester_sem);

            pthread_mutex_lock(&requester_lock);
            line[strcspn(line, "\r\n")] = '\0';
            strncpy(s->array[s->requester_pos], line, MAX_NAME_LENGTH);
            fprintf(out, "%s\n", line);
            num_serviced += 1;
            s->requester_pos = (s->requester_pos + 1) % ARRAY_SIZE;
            s->num_elements = s->num_elements + 1;
            pthread_mutex_unlock(&requester_lock);

            sem_post(&resolver_sem);
        }
        fclose(in);
    }
    fclose(out);
    pthread_mutex_lock(&requester_lock);
    requesters_done = 1;
    pthread_mutex_unlock(&requester_lock);
    gettimeofday(&t1, NULL);
    double elapsed = (t1.tv_sec - t0.tv_sec) + (t1.tv_usec - t0.tv_usec)/1e6;
    printf("thread: %lu serviced %d files in %.6f seconds\n", pid, num_serviced, elapsed);
    return NULL;
}

void* array_resolver(void *arg){
    int hostnamed_resolved = 0;
    pthread_t pid = pthread_self();
    array *s = arg;
    struct timeval t0, t1;
    gettimeofday(&t0, NULL);
    FILE *out = fopen(global_resolved_logs, "a");
    if(!out){
        perror("Failed to open resolved log\n");
        return NULL;
    }
    while(1){
        sem_wait(&resolver_sem);

        pthread_mutex_lock(&resolver_lock);
        
        if(requesters_done && s->num_elements == 0) {
            pthread_mutex_unlock(&resolver_lock);
            break; 
        }

        if(s->num_elements == 0){
            pthread_mutex_unlock(&resolver_lock);
            continue;
        }

        struct addrinfo hints;
        struct addrinfo *servinfo;
        memset(&hints, 0, sizeof hints);
        hints.ai_family = AF_INET;

        char hostname[MAX_NAME_LENGTH];
        strncpy(hostname, s->array[s->resolver_pos], MAX_NAME_LENGTH);
        //printf("Resolved %s\n", hostname);
        hostnamed_resolved += 1;
        s->resolver_pos = (s->resolver_pos + 1) % ARRAY_SIZE;
        s->num_elements -= 1;
        pthread_mutex_unlock(&resolver_lock);

        int status = getaddrinfo(hostname, NULL, &hints, &servinfo);
        if (status != 0) {
            fprintf(out, "%s, NOT_RESOLVED\n", hostname);
            sem_post(&requester_sem);
            continue;
        }

        struct sockaddr_in *ipv4 = (struct sockaddr_in *)servinfo->ai_addr;
        char ipstr[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &ipv4->sin_addr, ipstr, sizeof ipstr);

        fprintf(out, "%s, %s\n", hostname, ipstr);
        freeaddrinfo(servinfo);

        sem_post(&requester_sem);

        pthread_mutex_lock(&resolved_count_lock);
        resolved_count += 1;
        pthread_mutex_unlock(&resolved_count_lock);
    }
    gettimeofday(&t1, NULL);
    double elapsed = (t1.tv_sec  - t0.tv_sec) + (t1.tv_usec - t0.tv_usec)/1e6;
    printf("thread: %lu resolved %d in %.6f seconds\n", pid, hostnamed_resolved, elapsed);
    return NULL;
}



int main(int argc, char *argv[]) {
    struct timeval t0, t1;
    gettimeofday(&t0, NULL);
    int num_requesters = atoi(argv[1]);
    int num_resolvers = atoi(argv[2]);
    global_serviced_logs = argv[3];
    global_resolved_logs = argv[4];
    global_input_files = &argv[5];
    global_num_files = argc - 5;

    int total_hostnames = 0;
    for (int i = 0; i < global_num_files; i++) {
        FILE *f = fopen(global_input_files[i], "r");
        if(!f){
            continue;
        }
        char line[MAX_NAME_LENGTH];
        while(fgets(line, sizeof(line), f)) {
            total_hostnames++;
        }
        fclose(f);
    }

    global_total_hostnames = total_hostnames;

    if(argc < 6) {
        fprintf(stderr, "Too little arguments\n");
        return 1;
    }
    if(global_num_files > MAX_INPUT_FILES){
        fprintf(stderr, "Too many files");
        return 1;
    }
    if(global_num_files <= 0){
        fprintf(stderr, "No input file given");
        return 1;
    }
    if(num_requesters > MAX_REQUESTER_THREADS){
        fprintf(stderr, "Too many requesters(max 10)");
        return 1;
    }
    if(num_requesters <= 0){
        fprintf(stderr, "No requesters given(max 10)");
        return 1;
    }
    if(num_resolvers > MAX_RESOLVER_THREADS){
        fprintf(stderr, "Too many resolvers(max 10)");
        return 1;
    }
    if(num_resolvers <= 0){
        fprintf(stderr, "No resolvers given(max 10)");
        return 1;
    }

    pthread_t requester_threads[MAX_REQUESTER_THREADS];
    pthread_t resolver_threads[MAX_RESOLVER_THREADS];
    array shared_array;
    array_init(&shared_array);

    for(int i = 0; i < num_requesters; i++) {
        pthread_create(&requester_threads[i], NULL, array_requester, &shared_array);
    }

    for(int i = 0; i < num_resolvers; i++) {
        pthread_create(&resolver_threads[i], NULL, array_resolver, &shared_array);
    }

    for(int i = 0; i < num_requesters; i++) {
        pthread_join(requester_threads[i], NULL);
    }

    pthread_mutex_lock(&requester_lock);
    requesters_done = 1;
    pthread_mutex_unlock(&requester_lock);

    for(int i = 0; i < num_resolvers; i++){
        sem_post(&resolver_sem);
    }

    for(int i = 0; i < num_resolvers; i++) {
        pthread_join(resolver_threads[i], NULL);
    }
    array_free(&shared_array);
    gettimeofday(&t1, NULL);
    double elapsed = (t1.tv_sec  - t0.tv_sec) + (t1.tv_usec - t0.tv_usec)/1e6;
    printf("multi-lookup: total time is %.6f seconds\n", elapsed);

    return 0;
}