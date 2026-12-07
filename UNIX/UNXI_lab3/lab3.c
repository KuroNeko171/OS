#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <openssl/evp.h>

#define BUFFER_SIZE 8192
#define HASH_SIZE 65

typedef struct {
    char *path;
    char hash[HASH_SIZE];
} File;

File *files = NULL;
size_t file_count = 0;


void add_file(const char *path) {
    File *temp = (File *)realloc(files, (file_count + 1) * sizeof(File));
    if (temp == NULL) {
        perror("realloc");
        exit(1);
    }

    files = temp;
    files[file_count].path = strdup(path);

    if (files[file_count].path == NULL) {
        perror("strdup");
        exit(1);
    }

    files[file_count].hash[0] = '\0';
    file_count++;
}


void scan_directory(const char *path) {
    DIR *dir = opendir(path);

    if (dir == NULL) {
        perror(path);
        return;
    }

    struct dirent *entry;

    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 ||
            strcmp(entry->d_name, "..") == 0) {
            continue;
        }

        size_t length = strlen(path) + strlen(entry->d_name) + 2;
        char *full_path = malloc(length);

        if (full_path == NULL) {
            perror("malloc");
            closedir(dir);
            exit(1);
        }

        snprintf(full_path, length, "%s/%s", path, entry->d_name);

        struct stat st;

        if (lstat(full_path, &st) == -1) {
            perror(full_path);
        }
        else if (S_ISDIR(st.st_mode)) {
            scan_directory(full_path);
        }
        else if (S_ISREG(st.st_mode)) {
            add_file(full_path);
        }

        free(full_path);
    }

    closedir(dir);
}


int calculate_hash(const char *path, char *hash) {
    FILE *file = fopen(path, "rb");

    if (file == NULL) {
        perror(path);
        return 0;
    }

    EVP_MD_CTX *ctx = EVP_MD_CTX_new();

    if (ctx == NULL) {
        fclose(file);
        return 0;
    }

    if (EVP_DigestInit_ex(ctx, EVP_sha256(), NULL) != 1) {
        EVP_MD_CTX_free(ctx);
        fclose(file);
        return 0;
    }

    unsigned char buffer[BUFFER_SIZE];
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int hash_length;

    size_t bytes_read;

    while ((bytes_read = fread(buffer, 1, BUFFER_SIZE, file)) > 0) {
        if (EVP_DigestUpdate(ctx, buffer, bytes_read) != 1) {
            EVP_MD_CTX_free(ctx);
            fclose(file);
            return 0;
        }
    }

    if (ferror(file)) {
        EVP_MD_CTX_free(ctx);
        fclose(file);
        return 0;
    }

    if (EVP_DigestFinal_ex(ctx, digest, &hash_length) != 1) {
        EVP_MD_CTX_free(ctx);
        fclose(file);
        return 0;
    }

    EVP_MD_CTX_free(ctx);
    fclose(file);

    for (unsigned int i = 0; i < hash_length; i++) {
        sprintf(hash + i * 2, "%02x", digest[i]);
    }

    hash[hash_length * 2] = '\0';

    return 1;
}


int compare_files(const char *path1, const char *path2) {
    FILE *file1 = fopen(path1, "rb");
    FILE *file2 = fopen(path2, "rb");

    if (file1 == NULL || file2 == NULL) {
        if (file1 != NULL) fclose(file1);
        if (file2 != NULL) fclose(file2);
        return 0;
    }

    unsigned char buffer1[BUFFER_SIZE];
    unsigned char buffer2[BUFFER_SIZE];

    int equal = 1;

    while (1) {
        size_t n1 = fread(buffer1, 1, BUFFER_SIZE, file1);
        size_t n2 = fread(buffer2, 1, BUFFER_SIZE, file2);

        if (n1 != n2 || memcmp(buffer1, buffer2, n1) != 0) {
            equal = 0;
            break;
        }

        if (n1 < BUFFER_SIZE) {
            if (ferror(file1) || ferror(file2)) {
                equal = 0;
            }
            break;
        }
    }

    fclose(file1);
    fclose(file2);

    return equal;
}


int replace_file(const char *original, const char *duplicate) {
    struct stat st1, st2;

    if (stat(original, &st1) == -1 ||
        stat(duplicate, &st2) == -1) {
        perror("stat");
        return 0;
    }

   
    if (st1.st_dev == st2.st_dev &&
        st1.st_ino == st2.st_ino) {
        return 1;
    }

    
    if (st1.st_dev != st2.st_dev) {
        printf("Different filesystems: %s\n", duplicate);
        return 0;
    }

    size_t length = strlen(duplicate) + sizeof(".tmpXXXXXX");
    char *temp = malloc(length);

    if (temp == NULL) {
        perror("malloc");
        return 0;
    }

    snprintf(temp, length, "%s.tmpXXXXXX", duplicate);

    
    int fd = mkstemp(temp);

    if (fd == -1) {
        perror("mkstemp");
        free(temp);
        return 0;
    }

    close(fd);
    unlink(temp);

   
    if (link(original, temp) == -1) {
        perror("link");
        free(temp);
        return 0;
    }

    
    if (rename(temp, duplicate) == -1) {
        perror("rename");
        unlink(temp);
        free(temp);
        return 0;
    }

    printf("Replaced: %s\n", duplicate);
    printf("Original: %s\n\n", original);

    free(temp);
    return 1;
}

int main(int argc, char *argv[]) {
    if (argc != 2) {
        printf("Usage: %s <directory>\n", argv[0]);
        return 1;
    }

    struct stat st;

    if (stat(argv[1], &st) == -1 || !S_ISDIR(st.st_mode)) {
        printf("Invalid directory\n");
        return 1;
    }

    
    scan_directory(argv[1]);

    printf("Found files: %zu\n\n", file_count);

    
    for (size_t i = 0; i < file_count; i++) {
        calculate_hash(files[i].path, files[i].hash);
    }

    
    int links_created = 0;

    for (size_t i = 0; i < file_count; i++) {
        if (files[i].hash[0] == '\0') {
            continue;
        }

        for (size_t j = i + 1; j < file_count; j++) {
            if (strcmp(files[i].hash, files[j].hash) != 0) {
                continue;
            }

            
            if (compare_files(files[i].path, files[j].path)) {
                
                if (replace_file(files[i].path, files[j].path)) {
                    links_created++;
                }
            }
        }
    }

  
    for (size_t i = 0; i < file_count; i++) {
        free(files[i].path);
    }

    free(files);

    printf("Created hard links: %d\n", links_created);

    return 0;
}
