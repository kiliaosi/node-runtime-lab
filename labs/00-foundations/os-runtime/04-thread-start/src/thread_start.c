#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>

// 测试编辑
int shared_num = 0;
pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;

// 任务队列

typedef struct {
  int value[10];
  int head;
  int tail;
} TaskQueue;

TaskQueue task_queue = {.head = 0, .tail = 0};

bool push_task(int value) {
  pthread_mutex_lock(&mutex);

  if (task_queue.tail + 1 == task_queue.head || (task_queue.tail == 9 && task_queue.head == 0)) {
    printf("Task queue is full, cannot push task %d\n", value);
    pthread_mutex_unlock(&mutex);
    return false;
  }
  task_queue.value[task_queue.tail] = value;
  task_queue.tail = (task_queue.tail + 1) % 10;
  pthread_mutex_unlock(&mutex);
  return true;
}

bool take_task(int* value) {
  pthread_mutex_lock(&mutex);
  if (task_queue.head == task_queue.tail) {
    pthread_mutex_unlock(&mutex);
    return false;
  }
  *value = task_queue.value[task_queue.head];
  task_queue.head = (task_queue.head + 1) % 10;
  pthread_mutex_unlock(&mutex);
  return true;
}

static void* worker(void* arg) {
  int value2;

  (void)arg;

  while (take_task(&value2)) {
    pthread_mutex_lock(&mutex);
    shared_num += value2;
    printf("%d\n", value2);

    pthread_mutex_unlock(&mutex);
  }

  return NULL;
}

int main(void) {
  pthread_t threads[2];

  // 任务入队
  push_task(42);
  push_task(99);
  push_task(7);

  for (int i = 0; i < 2; i++) {
    pthread_create(&threads[i], NULL, worker, NULL);
  }

  // TODO: Create two threads, passing a different task address to each.
  for (int i = 0; i < 2; i++) {
    pthread_join(threads[i], NULL);
  }
  // TODO: Join both threads before printing.

  printf("total=%d", shared_num);

  puts("main done");
  return 0;
}
