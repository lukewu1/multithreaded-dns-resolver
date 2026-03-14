#include <sys/time.h>    
#include <stdio.h>      
#include <stdlib.h>      
#include <string.h>      
#include <sys/types.h>   
#include <sys/socket.h> 
#include <netdb.h>       
#include <netinet/in.h>  
#include <arpa/inet.h>   

int main(int argc, char *argv[]) {
    if (argc < 3) {
        fprintf(stderr, "Too little arguments");
        return 1;
    }

    struct timeval t0, t1;
    gettimeofday(&t0, NULL);

    FILE *out = fopen(argv[1], "w");
    if (!out) {
        perror(argv[1]);
        return 1;
    }

    for (int i = 2; i < argc; i++) {
        FILE *in = fopen(argv[i], "r");
        if (!in) {
            fprintf(stderr, "Invalid file: %s\n", argv[i]);
            continue;
        }

        char line[100];
        while (fgets(line, sizeof line, in)) {
            line[strcspn(line, "\r\n")] = '\0';

            struct addrinfo hints;
            struct addrinfo *servinfo;
            memset(&hints, 0, sizeof hints);
            hints.ai_family = AF_INET;

            int status = getaddrinfo(line, NULL, &hints, &servinfo);
            if (status != 0) {
                fprintf(out, "%s, NOT_RESOLVED\n", line);
                continue;
            }

            struct sockaddr_in *ipv4 = (struct sockaddr_in *)servinfo->ai_addr;
            char ipstr[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &ipv4->sin_addr, ipstr, sizeof ipstr);

            fprintf(out, "%s, %s\n", line, ipstr);
            freeaddrinfo(servinfo);
        }
        fclose(in);
    }
    fclose(out);
    gettimeofday(&t1, NULL);
    double elapsed = (t1.tv_sec  - t0.tv_sec) + (t1.tv_usec - t0.tv_usec)/1e6;
    printf("extra_pa lookup: total time is %.6f seconds\n", elapsed);

    return 0;
}