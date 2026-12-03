# F03 管道、就绪通知与共享内存

2026-12-03。本节通过时序推演、接口手册和示例代码学习 OS06，并回到 OS03、OS04，把共享映射与进程间同步连起来。

## 从文件持久化到内存抖动

- 在同一目录用临时文件替换配置时，先写完临时文件并对文件执行 `fsync`，成功后用 `rename` 替换目标名，再对父目录执行 `fsync`。前一次同步文件内容，后一次同步目录项变更。其他进程在替换时看到完整的旧版或新版，断电后能否保留这次改名还取决于目录更新是否持久化。[fsync(2)](https://man7.org/linux/man-pages/man2/fsync.2.html) · [rename(2)](https://man7.org/linux/man-pages/man2/rename.2.html)
- 工作集大于可驻留空间时，刚淘汰的页可能马上又被访问。例如只有两个页框，循环访问 A、B、C，按 LRU 置换会不断缺页。系统忙于调页，程序的有效进展很少，这就是内存抖动。

## 一根管道的两端

在 `ls | wc -l` 中，shell 将左边进程的标准输出接到管道写端，将右边进程的标准输入接到读端。进程持有 fd，缓冲区和等待队列由内核维护。对于本机管道，写线程执行 `write` 时就能触发读端的唤醒。读线程阻塞期间不占用 CPU，被唤醒后先变为就绪，等调度器分配 CPU 才继续。[pipe(7)](https://man7.org/linux/man-pages/man7/pipe.7.html)

| 管道状态 | 调用结果 |
| --- | --- |
| 缓冲区有数据 | `read` 取走实际读到的字节。写端已关闭时，仍可读完剩余数据。 |
| 缓冲区为空，还有写端打开 | 阻塞读等待。设置 `O_NONBLOCK` 后返回 -1，`errno` 为 `EAGAIN`。 |
| 缓冲区为空，所有写端引用都已关闭 | `read` 返回 0，表示 EOF。父进程或子进程多留一份写端，都可能推迟 EOF。 |
| 所有读端都已关闭，仍然写入 | 写进程收到 `SIGPIPE`，默认动作是终止。忽略或处理此信号后，失败的 `write` 返回 -1，`errno` 为 `EPIPE`。 |

## 管道 B 写入数据时，谁知道 B 就绪了

| 接口 | 在哪里登记 | 等待返回后从哪里找结果 |
| --- | --- | --- |
| `select` | 每次传入关注读、写等事件的 fd 集合 | 内核改写集合以保留就绪项。常见 glibc 的 `fd_set` 要求 fd 数值小于 1024。 |
| `poll` | 每次传入 `pollfd[]`，其中 `fd` 和 `events` 为输入 | 查看各项的 `revents`。Linux 会在需要等待时临时登记，睡眠期间不扫描，醒后在同一次系统调用里重新检查整张表。 |
| `epoll` | `epoll_create1` 创建实例，`epoll_ctl(ADD)` 长期登记关注项 | 管道通知回调时，回调记下 B，并可唤醒实例上的等待线程。`epoll_wait` 复核就绪候选项，将事件写入结果数组。 |

`epoll_wait` 返回正数表示有效结果条数，0 表示超时，-1 表示出错。它可以在循环里调用，登记只需做一次。内核保存登记时的事件和用户标记，所以用户态可以复用同一个 `struct epoll_event`。默认水平触发下，若还有数据可读，后续等待仍可报告。真正取走字节的是 `read`。[poll(2)](https://man7.org/linux/man-pages/man2/poll.2.html) · [select(2)](https://man7.org/linux/man-pages/man2/select.2.html) · [epoll_wait(2)](https://man7.org/linux/man-pages/man2/epoll_wait.2.html)

停止监听一项可用 `EPOLL_CTL_DEL`。同一打开记录还有 `dup` 或 `fork` 留下的描述符时，只关闭原 fd 可能仍会收到事件。最后一个指向 epoll 实例的 fd 关闭后，内核释放实例及登记。源码讲解中看过红黑树、就绪链表和 `epitem`，目前掌握到登记、通知与复核的整体流程。监听少量 fd 且只等一次时，`poll` 的扫描成本很低。长期监听大量 fd 而每轮只有少量就绪时，epoll 可以省掉反复全表扫描。[epoll(7)](https://man7.org/linux/man-pages/man7/epoll.7.html) · [Linux eventpoll.c](https://codebrowser.dev/linux/linux/fs/eventpoll.c.html)

## 共享内存里只有一个任务槽

父进程在 `fork` 之前建立匿名 `MAP_SHARED` 映射，子进程继承后能修改同一个任务槽。独立启动的进程还可以按名字用 `shm_open` 打开同一个共享对象，再各自映射。System V 提供 `shmget` 和 `shmat`，分别取得共享段标识和可访问地址。[mmap(2)](https://man7.org/linux/man-pages/man2/mmap.2.html) · [shm_open(3)](https://man7.org/linux/man-pages/man3/shm_open.3.html) · [shmat(2)](https://man7.org/linux/man-pages/man2/shmat.2.html)

口头推演中，子进程先写 42 并通知，再覆盖为 99 并通知，父进程随后才运行。学生判断两次观察均为 **99**。管道可以留住两个通知，同一个槽只保留最后写入的值。若每个任务都要处理，父进程读走数据后还需要归还槽位。

| 子进程放任务 | 父进程取任务 |
| --- | --- |
| `sem_wait(&s->empty)` 取空位票 | `sem_wait(&s->full)` 等任务票 |
| 把任务写入共享槽 | 把任务复制到自己的局部变量 |
| `sem_post(&s->full)` 发任务票 | `sem_post(&s->empty)` 归还空位票 |

学生用“P 取票、V 发票”复述了信号量。父进程在共享内存中放置两个 `sem_t`，在 `fork` 前各初始化一次。调用 `sem_init(&s->empty, 1, 1)` 和 `sem_init(&s->full, 1, 0)` 时，第二个参数指定跨进程使用，第三个参数给出票数。父进程迟迟没被调度时，子进程会阻塞在第二次取空位票，直到父进程复制完 42 后归还槽位。[sem_init(3)](https://man7.org/linux/man-pages/man3/sem_init.3.html) · [sem_wait(3)](https://man7.org/linux/man-pages/man3/sem_wait.3.html) · [sem_post(3)](https://man7.org/linux/man-pages/man3/sem_post.3.html)

## 续学位置

本节证据为口头回答、手册核对和示例阅读。管道、epoll 和跨进程信号量的独立编译运行仍待验证。下一课从本机 Unix 域 socket 与 `socketpair` 开始，比较双向收发与管道的区别，再把 socket 的可读事件接回 epoll。
