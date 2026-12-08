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

## 本机 Unix 域 socket 与 `socketpair`

2026-12-07 至 2026-12-08。本节以口头推演和概念辨析学习本机 Unix 域 socket（`AF_UNIX`）的双向通道、连接建立与 `epoll` 接入。

- **`socketpair` 与管道的对比**：一根 `pipe` 只有一条单向缓冲区；`socketpair(AF_UNIX, type, 0, sv)` 一次返回两个已互联的 socket 描述符 `sv[0]`、`sv[1]`，内核为其维护两条独立单向接收缓冲区（全双工），纯内核内存搬运、不经网卡与 IP/TCP 协议栈。[socketpair(2)](https://man7.org/linux/man-pages/man2/socketpair.2.html) · [unix(7)](https://man7.org/linux/man-pages/man7/unix.7.html)
- **父子进程如何共享 `socketpair`**：与 `pipe`、匿名 `MAP_SHARED` 一致，不是通过共享内存传递，而是在 `fork` 之前由父进程创建，`fork` 时内核复制父进程 fd 表使子进程指向内核中同一对 socket（底层打开文件描述引用计数加 1），随后父子各自 `close` 不需要的一端。若子进程再执行 `exec`，未设置 `FD_CLOEXEC` 的 fd 仍保持打开，可通过环境变量或命令行参数传递编号（例如 Node.js `child_process.fork()` 的 `NODE_CHANNEL_FD`）。
- **全关闭 `close` 与半关闭 `shutdown`**：
  - `close(fd)` 释放本进程的 fd 编号并把底层引用计数减 1，关闭后本进程不能再从该 fd 读或写。
  - `shutdown(fd, SHUT_WR)` 直接作用于底层 socket 对象，只关闭写方向：对端读完缓冲区残余字节后，`read` 返回 `0`（EOF）；反向读通道仍保持畅通，可继续接收对端响应。`shutdown` 不释放 fd 编号，收发结束后仍须调用 `close`。[shutdown(2)](https://man7.org/linux/man-pages/man2/shutdown.2.html)
- **`SOCK_STREAM` 与 `SOCK_DGRAM` 的消息边界**：
  - `SOCK_STREAM` 是无边界字节流，连续两次写入 `"hi"` 和 `"ok"` 可能被一次 `read` 合并读出 `"hiok"`，应用层必须自行分帧。
  - 本机 `AF_UNIX` 的 `SOCK_DGRAM` 在内核内存中可靠且保序地保留报文边界，一次 `read` 只取一条完整数据报；但若接收缓冲区小于报文长度（如 `buf` 只有 1 字节读 `"hi"`），该报文超出部分会被内核直接截断丢弃，下次 `read` 取下一条报文。
- **命名 Unix 域 socket 的五步生命周期**：独立无亲缘进程无法靠 `fork` 继承 `socketpair`，需要通过文件系统路径汇合：

| 步骤 | 作用与内核对象变化 |
| --- | --- |
| `listen_fd = socket(AF_UNIX, SOCK_STREAM, 0)` | 创建空白 socket 对象并挂到进程 fd 表，此时尚不能接连接或收发数据。 |
| `bind(listen_fd, "/tmp/demo.sock")` | 在文件系统创建类型为 `s` 的目录项作为地址入口，可复用文件权限控制访问；通信字节不落盘，故 `ls -l` 大小始终为 `0`。 |
| `listen(listen_fd, backlog)` | 将 `listen_fd` 转为监听 socket，并配好已完成连接队列；`listen_fd` 终身只接新客，不做业务 `read`/`write`。 |
| 客户端 `connect("/tmp/demo.sock")` | 内核新建一个独立的已连接 socket 对象，与客户端 `client_fd` 双向打通并排入服务端连接队列；客户端此时即可先写入数据到该连接接收缓冲区。 |
| `conn_fd = accept(listen_fd, ...)` | 从连接队列队头取出一个已连接 socket，在服务端 fd 表分配**全新编号 `conn_fd`**。每个客户端对应独立 `conn_fd`，与 `listen_fd` 生命周期彼此独立。[accept(2)](https://man7.org/linux/man-pages/man2/accept.2.html) |

- **崩溃残留与 `EADDRINUSE`**：服务端被 `kill -9` 后，内核立即销毁进程、回收所有 fd 与内存中的 `listen_fd`（不存在 TCP 的 `TIME_WAIT`），但不会自动 `unlink` 文件系统里已创建的 `/tmp/demo.sock` 空壳目录项。重启直接 `bind` 同路径会因路径名已存在而报 `EADDRINUSE`，需在确认无存活实例的前提下先清理残留路径。
- **传递文件描述符（`SCM_RIGHTS`）**：Unix 域 socket 可经 `sendmsg`/`recvmsg` 控制消息把打开的 fd 安装到另一进程 fd 表中（底层打开文件描述引用计数加 1），这是管道和共享内存做不到的能力，也是 Node.js `cluster` 分发连接句柄的底层机制。

## 将 socket 接入 `epoll` 与 EOF、延时分工

- **`listen_fd` 接入 `epoll`**：在默认水平触发（LT）下，`listen_fd` 可读（`EPOLLIN`）的判定条件是“已完成连接队列非空”。若收到就绪通知后未调用 `accept`，下一轮 `epoll_wait` 会立刻再次返回 `listen_fd` 就绪。面对大量并发连接，传统 POSIX 接口仍须逐个 `accept` 领取独立 `conn_fd`；工程上通常把 `listen_fd` 设为 `O_NONBLOCK`，在收到 `EPOLLIN` 后循环 `accept` 直至 `EAGAIN`，并受 `backlog` 与进程最大文件数（`ulimit -n` / `EMFILE`）约束。
- **`conn_fd` 的 EOF 与 LT 空转陷阱**：在 `epoll` 中，“可读（`EPOLLIN`）”的精确含义是**此刻调用 `read` 不会阻塞**。对端调用 `shutdown(SHUT_WR)` 且服务端把残余数据读空后，再调 `read` 会立刻返回 `0`（EOF），因此 LT 下 `epoll_wait` 仍会持续报告 `conn_fd` 可读。若服务端收到 `0` 后既不 `close` 也不从 `epoll` 移除或摘掉 `EPOLLIN`，事件循环会 0 ms 反复返回，直接触发单核 CPU 100% 空转；若只移除关注但不 `close`，则会造成 fd 泄漏直至 `EMFILE`。
- **半关闭与延时回写的职责边界**：当客户端半关闭写端、服务端还需延时一段时间计算并写回响应时，不能立刻 `close(conn_fd)`，而应先 `epoll_ctl(epfd, EPOLL_CTL_DEL, conn_fd, NULL)`（或 `EPOLL_CTL_MOD` 去掉 `EPOLLIN`）止住空转——**从 `epoll` 退订不会关闭 `conn_fd`**，socket 仍可正常 `write`。延时触发由定时器负责：常见方式为用户态最小堆配合 `epoll_wait` 的 `timeout` 参数（与 libuv `uv_backend_timeout` 一致），或使用 Linux `timerfd_create` 将定时器注册为 fd 接入同一 `epoll`。[timerfd_create(2)](https://man7.org/linux/man-pages/man2/timerfd_create.2.html)

## 续学位置

本节证据为口头推演、概念纠偏和接口核对。管道、Unix 域 socket、`epoll` 和跨进程信号量的独立编码实测仍待在本地 Linux 环境补齐。下一课从 OS06 进阶继续：**边缘触发（ET）、短读写（short read/write）与可写事件背压（`EPOLLOUT`）**，随后衔接 OS07 网络路径。
