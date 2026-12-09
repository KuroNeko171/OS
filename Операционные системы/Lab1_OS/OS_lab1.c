#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>


typedef struct {
    int  id;
    char text[64];
} Event;


typedef struct {
    pthread_mutex_t mutex;
    pthread_cond_t  cond_ready;   
    bool   ready;                 
    pthread_cond_t  cond_free;    
    bool   stopping;
    Event *data;
} Monitor;

static void monitor_init(Monitor *m)
{
    pthread_mutex_init(&m->mutex, NULL);
    pthread_cond_init(&m->cond_ready, NULL);
    pthread_cond_init(&m->cond_free, NULL);
    m->ready = false;
    m->stopping = false;
    m->data = NULL;
}

static void monitor_destroy(Monitor *m)
{
    pthread_cond_destroy(&m->cond_free);
    pthread_cond_destroy(&m->cond_ready);
    pthread_mutex_destroy(&m->mutex);
}


static void monitor_provide(Monitor *m, Event *e)
{
    pthread_mutex_lock(&m->mutex);
    while (m->ready)                              
        pthread_cond_wait(&m->cond_free, &m->mutex);
    m->data = e;
    m->ready = true;
    printf("Producer: sent %s\n", e->text);
    fflush(stdout);
    pthread_cond_signal(&m->cond_ready);
    pthread_mutex_unlock(&m->mutex);
}


static Event *monitor_consume(Monitor *m)
{
    pthread_mutex_lock(&m->mutex);
    while (!m->ready && !m->stopping)            
        pthread_cond_wait(&m->cond_ready, &m->mutex);
    if (!m->ready) {                              
        pthread_mutex_unlock(&m->mutex);
        return NULL;
    }
    Event *e = m->data;
    m->data = NULL;
    m->ready = false;
    printf("Consumer: received %s\n", e->text);
    fflush(stdout);
    pthread_cond_signal(&m->cond_free);
    pthread_mutex_unlock(&m->mutex);
    return e;                                     
}


static void monitor_stop(Monitor *m)
{
    pthread_mutex_lock(&m->mutex);
    m->stopping = true;
    pthread_cond_broadcast(&m->cond_ready);
    pthread_cond_broadcast(&m->cond_free);
    pthread_mutex_unlock(&m->mutex);
}

static Monitor monitor;

static void *producer(void *arg)
{
    (void)arg;
    int id = 0;
    while (true) {
        sleep(1);                                 
        Event *e = malloc(sizeof(Event));
        if (e == NULL)
            break;
        e->id = ++id;
        snprintf(e->text, sizeof(e->text), "event #%d", e->id);
        monitor_provide(&monitor, e);
    }
    monitor_stop(&monitor);
    return NULL;
}

static void *consumer(void *arg)
{
    (void)arg;
    Event *e;
    while ((e = monitor_consume(&monitor)) != NULL) {
       
        free(e);
    }
    return NULL;
}

int main(void)
{
    pthread_t p, c;
    monitor_init(&monitor);
    pthread_create(&c, NULL, consumer, NULL);
    pthread_create(&p, NULL, producer, NULL);
    pthread_join(p, NULL);
    pthread_join(c, NULL);
    monitor_destroy(&monitor);  
    return 0;
}