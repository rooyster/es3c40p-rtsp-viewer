#pragma once
#include <pthread.h>
#include <sched.h>
#ifndef PTHREAD_SCOPE_SYSTEM
#define PTHREAD_SCOPE_SYSTEM 0
#endif
#ifndef SCHED_FIFO
#define SCHED_FIFO 1
#endif
static inline int esp_oh_attr_setscope(pthread_attr_t *a, int s) { (void)a; (void)s; return 0; }
static inline int esp_oh_attr_setschedpolicy(pthread_attr_t *a, int p) { (void)a; (void)p; return 0; }
#define pthread_attr_setscope esp_oh_attr_setscope
#define pthread_attr_setschedpolicy esp_oh_attr_setschedpolicy
