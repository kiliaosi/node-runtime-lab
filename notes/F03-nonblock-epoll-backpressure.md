# F03 非阻塞 I/O、短读写、`EPOLLOUT` 背压与 `epoll` 深入

2026-12-09。本节以循序渐进的机制拆解、口头复述、4 题盲测纠偏和参考代码阅读学习 OS06 进阶，同时把底层的内核缓冲、`epoll` 对象归属和磁盘文件阻塞与 Node.js / `libuv` 真实机制贯通起来。

## 内核缓冲区与 `write()` 的真实含义

- 进程与进程之间不是直接点对点读写，中间隔着**容量有限的内核内存缓冲区**：
  - 匿名管道（`pipe`）：Linux 默认通常为 **64 KB**（16 个 4 KB 页）。
  - Socket（Unix 域 socket / TCP socket）：单连接收/发缓冲默认常见约 **208 KB**（如 `rmem_default`/`wmem_default = 212992` 字节）；TCP 开启自动调优后可在高负载下动态扩展到数 MB。
  - 普通磁盘文件：写先进入内核的 **页缓存（Page Cache）**，整个机器的空闲物理内存均可按需用于页缓存，真正落盘需 `fsync`。
- **核心边界**：无论写 socket 还是写普通文件，`write()` 返回成功**只代表数据已从用户态拷贝进内核缓冲区**，绝不代表对端已经 `read()` 收到，也不代表已写入硬盘。

## 短读写与阻塞 vs 非阻塞（`O_NONBLOCK`）

- **短读 / 短写（Short Read / Short Write）**：对 socket 或管道调 `read`/`write` 时，返回值大于 `0` 但小于请求长度。
  - 短读：缓冲区当前只到了 300 字节而请求读 1000 字节，内核立即返回 300，剩余字节留待后续继续读。
  - 短写：非阻塞模式下想写 100 KB 而发送缓冲只剩 20 KB 空位，内核立即装入 20 KB 并返回 `20480`；继续写剩余 80 KB 时空位为 `0`，立即返回 `-1` 且 `errno == EAGAIN`（Linux 上与 `EWOULDBLOCK` 等价）。
- **注意命名**：`O_NONBLOCK` 本身表示**非阻塞**（通过 `fcntl(fd, F_SETFL, flags | O_NONBLOCK)` 开启）。
- **两种模式到底阻塞在哪里**：

| 调用 | 默认阻塞模式 | `O_NONBLOCK` + `epoll` 模式 |
| --- | --- | --- |
| `read`（缓冲空、对端未关） | 卡在该 fd 休眠死等 | 立即返 `-1 / EAGAIN` |
| `write`（发送缓冲满） | 卡在该 fd 休眠死等（单线程下拖死所有其他连接） | 能写多少先返回多少，满时返 `-1 / EAGAIN` |
| `accept`（连接队列空） | 卡在该 fd 休眠死等 | 立即返 `-1 / EAGAIN` |
| `connect`（网络建连未完成） | 卡在该 fd 休眠死等 | 立即返 `-1 / EINPROGRESS` |
| **整个线程真正休眠处** | 分散卡死在任意具体 fd 上 | **全程序只有唯一休眠点：`epoll_wait()`**（替所有 fd 一起休眠，无事时 0% CPU，可通过 `timeout` 精确控制 `-1` / `>0` / `0`） |

## 用户态发送队列、`EPOLLOUT` 与背压（Backpressure）

当非阻塞 `write` 遇到 `-1 / EAGAIN`（例如 100 KB 已写出 20 KB，剩 80 KB 发不出去）：

1. **暂存用户态发送队列**：把剩余 80 KB 放入进程堆内存中专属于该连接的待发送队列。
2. **临时挂上 `EPOLLOUT`**：通过 `epoll_ctl(MOD)` 额外关注 `EPOLLOUT`（内核发送缓冲腾出空位时通知）。
3. **收到 `EPOLLOUT` 继续写**：从队列取出剩余字节继续 `write`；若再次遇 `EAGAIN` 则保留 `EPOLLOUT` 等下一轮。
4. **发空后必须立刻摘掉 `EPOLLOUT`**：正常连接绝大多数时间发送缓冲区都有空位，若队列已空却不摘掉 `EPOLLOUT`，水平触发（LT）下 `epoll_wait` 会 0 ms 反复返回可写，导致单核 CPU 100% 空转。
5. **背压（Backpressure）**：若下游持续卡死不读、上游却不停往用户态待发队列灌数据，内核不会拦截，最终会把进程堆内存撑爆导致 **OOM 崩溃**。因此需要为队列设置水位上限：超水位时暂停上游生产，等 `EPOLLOUT` 消化完队列后再恢复。

## `epoll` 水平触发（LT） vs 边缘触发（ET）

以“1000 字节进入接收缓冲，服务端只调了 1 次 `read(fd, buf, 400)`”为例：

- **水平触发（LT，默认；`libuv` / Redis 默认）**：关注**当前状态**。缓冲区还剩 600 字节，下一轮 `epoll_wait` 仍会继续通知可读。容错高、不易漏数据，且可避免单个大流量连接长时间霸占循环饿死其他连接（配合 `O_NONBLOCK` 防止写阻塞）。
- **边缘触发（ET，`EPOLLET`；Nginx 默认）**：只在**状态跳变瞬间通知 1 次**。若只读 400 字节就返回 `epoll_wait`，且对端不再发新数据，剩下 600 字节会永久卡死在缓冲区。
- **ET 两条铁律**：① `fd` 必须设为 **`O_NONBLOCK`**（否则读空时会阻塞卡死）；② 每次唤醒必须用 `while` 循环抽干（`read` / `accept`），直到返回 **`-1` 且 `errno == EAGAIN`** 才停止。[epoll(7)](https://man7.org/linux/man-pages/man7/epoll.7.html)

## 为什么 `epoll` 不支持普通磁盘文件？以及 Node.js 流与 `libuv` 线程池

### 1. 口语画面与书面解释

- **直觉画面**：`epoll` 是“等未知时间到达快递的门铃”（网络/管道）；普通磁盘文件**早就静静躺在仓库货架里了**，卡住线程的是去硬盘搬货的物理耗时，不是等消息到来，所以 Linux 在 `epoll_ctl(ADD)` 时直接拒收普通文件。
- **书面内核解释**：
  1. `epoll` 属于**I/O 就绪通知模型（Readiness Notification）**，依赖内核对象实现的 `file_operations->poll` 钩子监听“无数据 → 有数据”的异步就绪转换。
  2. 普通磁盘文件（regular file）按 POSIX 语义**始终处于可读/可写就绪状态（always ready）**，Linux 普通文件不提供事件等待式 `.poll` 实现，故 `epoll_ctl(EPOLL_CTL_ADD)` 直接返回 **`EPERM`**。
  3. 磁盘 `read`/`write` 阻塞并非等待数据到达，而是**未命中页缓存（Page Cache miss）**时等待底层块设备完成物理 I/O，且 `O_NONBLOCK` 对普通文件无效。完整硬件到调度链路如下：
     `用户 read() → 查 Page Cache（命中直接拷贝返回）→ 未命中则内核下发 DMA 指令把磁盘块搬入 Page Cache → 线程阻塞让出 CPU → DMA 完成后触发硬件中断 → 内核中断处理代码将线程标为 ready → 调度器稍后分配 CPU → 线程从 Page Cache 拷贝数据到用户 buf 并返回`。
  4. 因此异步文件 I/O 需采用**完成通知思路（Completion）**：`libuv` 用后台线程池（默认 4 线程，可通过 `UV_THREADPOOL_SIZE` 调整）替主循环线程扛阻塞，完成后经 `eventfd`/唤醒通道唤醒 `epoll_wait`；较新 Linux 原生方案为 `io_uring`，Windows 对应 IOCP。

### 2. Node.js `Stream.pipe` 与三种同名 `pipe` 辨析

- **三种“pipe”不是一回事**：
  - **OS `pipe()`**：内核系统调用，跨进程单向 64 KB 管道缓冲。
  - **Node.js `readable.pipe(writable)`**：同一进程主线程内的纯 JS 语法糖，本质是把 `EventEmitter`（`'data'` / `'drain'` / `'end'`）和背压（`write()` 返 `false` → `pause()`，`'drain'` → `resume()`）串起来，两个流对象之间只传递堆内存 `Buffer` 引用（注：`.pipe()` 不自动转发 `'error'`，工程上常改用 `stream.pipeline()`）。
  - **`libuv` 的 `uv_pipe_t`**：跨进程通信抽象，Linux 底层是 Unix 域 socket（`AF_UNIX`），Windows 底层是 Named Pipe。
- **用流拷贝 1 GB 大文件的接力机制**：不是一次性切成 16,384 个任务全扔进线程池，而是按需**单块接力**（每次默认 64 KB 投 1 个 `uv_fs_read` 到线程池 → 读完唤醒主线程交给 `WriteStream` 投 `uv_fs_write` → 按 `write()` 返回值与 `'drain'` 限速，直到返回 `0` 即 EOF）。
- **`fs.createReadStream()` 生命周期坑**：只创建不消费（不调 `.pipe()` / `.on('data')` / `.read()`）**不会触发 `read`**，但构造函数**会立刻提交 `uv_fs_open` 占用一个 fd**；若提前退出且未 `destroy()`，会造成 fd 泄漏。

## `poll` vs `epoll` 内核对象归属与执行流程复盘

- **`poll` 完整时序**：用户态准备好 `pollfd[]`（`fd` + `POLLIN`/`POLLOUT`）→ 每次调用整表拷入内核 → 扫描全表，已有就绪则填 `revents` 返回；否则挂到所有目标 fd 的等待队列并休眠 → 网卡/外设硬件中断到达，**内核中断处理代码**收包并仅负责把线程从 `block` 标为 `ready` → 调度器分配 CPU 后，**线程自己回到 `poll` 下半段**，重扫整张 `pollfd` 表填 `revents`，拆除所有等待队列项（`poll_freewait`），拷回用户态返回。
- **`epoll` 对象归属与生命周期**：
  - `epoll_create1(0)` 只在启动时调 1 次，内核在内核空间统一维护 `struct eventpoll` 实例（内含红黑树、就绪链表 `rdllist` 和实例自身等待队列），进程只持有整数 `epfd`。不同进程各自 `epoll_create1` 得到互相独立的实例（多进程服务端须**先 `fork` 再各自 `epoll_create1`**，防止共享同一个实例）。
  - **关键对象归属**：**等待队列属于 fd（如 socket）自身**，不属于红黑树节点。`epoll_ctl(ADD)` 一边在 `epoll` 红黑树创建节点 `epitem`，一边在 **socket 自身的等待队列**挂入回调函数 `ep_poll_callback`（携带指针指回 `epitem`）。

```text
[ Socket 对象自己 ]                                 [ epoll 实例 (struct eventpoll) ]
 └─ 等待队列 ──▶ 挂入回调 (ep_poll_callback) ──指回──▶ 红黑树节点 (epitem: fd=7, EPOLLIN)
                                                          │
                                              数据到达触发回调，把它挂进 ↓
                                                     [ 就绪链表 rdllist ]
```

  - 数据到达时，内核调用 socket 等待队列上的 `ep_poll_callback`：将对应 `epitem` 放入就绪链表，并把睡在 `epoll` 实例等待队列上的线程从 `block` 标为 `ready`。线程获得时间片回到 `epoll_wait` 下半段，复核就绪链表并仅将活跃事件拷回用户态 `events[]`（LT 会先放回链表以便下轮复核，ET 则移出等下次回调）。

## 为什么需要 `eventfd`（打通线程同步与 `epoll` 的桥梁）

- **结构性死结**：当主线程已无业务事件、外部发送端暂时无数据、主线程睡在 `epoll_wait()` 里时，若进程内部的后台工作线程（如读完文件的线程池线程）需要唤醒主线程：
  - 条件变量（`pthread_cond_signal`）和信号量（`sem_post`）都叫不醒睡在 `epoll_wait()` 里的线程（一个线程无法同时睡在两个不同的系统调用里）。
  - 唯一能叫醒 `epoll_wait()` 的方式，是让注册在该 `epoll` 红黑树中的某个 **fd** 变为可读。
- **`eventfd` 相比 `pipe`（self-pipe trick）的优势**：早年用匿名管道需占 **2 个 fd + 64 KB 缓冲区**且高频唤醒可能写满；`eventfd(0, EFD_NONBLOCK)` 只占 **1 个 fd**，内核里只存 **1 个 8 字节 `uint64_t` 计数器**，多次 `write` 写入 `1` 会直接累加（几乎不会塞满），主线程醒来 `read` 一次 8 字节即读取累计值并自动清零。[eventfd(2)](https://man7.org/linux/man-pages/man2/eventfd.2.html)
- **唤醒链条（无硬件中断）**：初始化时主线程把 `eventfd` 注册进自己的 `epoll` 实例（在其自身等待队列挂上 `ep_poll_callback`）；同进程后台线程共享 fd 表，调用 `write(efd, &one, 8)` 进入内核后，在 **`eventfd_write()` 内部直接同步调用 `wake_up_poll` → 触发 `ep_poll_callback`**，把 `epitem` 塞进主线程就绪链表并将主线程从 `block` 标为 `ready`。本质上没有新模型，只是把跨线程通知包装成特殊 fd 统一接入 `epoll`（这也是 `libuv` 中 `uv_async_send()` 在 Linux 上的底层实现）。
- **为什么 `libuv` 不把 `epoll_wait()` 放进子线程**：走到 `epoll_wait()` 时主线程已无待执行 JS 代码；有活干时 `epoll_wait` 直接返回不阻塞，没活干时主线程借 `epoll_wait` 主动休眠让出 CPU，后台线程池干完活戳 `eventfd` 即可秒醒，无需多一层线程切换与锁同步。

## 就绪模型（`epoll`） vs 完成模型（`io_uring` / Windows `IOCP`）

| 对比维度 | **就绪模型（Linux `epoll`）** | **完成模型（Windows `IOCP` / Linux `io_uring`）** |
| --- | --- | --- |
| **内核通知什么** | “现在可以去 `read`/`write` 了”（货到驿站，自己去搬） | “我已经帮你把 `read`/`write` 干完了”（货已搬进指定 `buf`） |
| **数据拷贝由谁发起** | 醒来后用户态亲自调用 `read`/`write` | 内核直接拷贝到用户态提前交出的 `buf` |
| **能否原生支持磁盘文件** | 否（`EPERM`，需线程池模拟） | 是（天然统一网络 I/O 与磁盘文件 I/O） |
| **`buf` 生命周期约束** | 调 `read` 时才需准备 `buf`，省空闲连接内存 | 请求完成/取消前，提前交出的 `buf` 绝不可释放（否则内存踩踏） |

`libuv` 在 Linux 上封装就绪模型 `epoll`（`src/unix`），在 Windows 上封装完成模型 `IOCP`（`src/win`），在上层统一成一致的回调接口；Linux 5.1+ 的 `io_uring` 则通过共享提交队列（SQ）与完成队列（CQ）将完成模型引入 Linux 并减少系统调用切换。

## 非阻塞 `epoll` 最小对照代码（Unix 域 socket + ET）

本段用于对照上述 5 步骨架（启动只建 1 次 `epoll`、唯一休眠点 `epoll_wait`、`O_NONBLOCK` + 循环抽干到 `EAGAIN`、EOF 移除关闭、短写偏移推进），待本地 Linux 环境就绪后实测：

```c
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#define SOCK_PATH  "/tmp/demo.sock"
#define MAX_EVENTS 64

static int set_nonblock(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    return (flags == -1) ? -1 : fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

static void close_conn(int epfd, int fd) {
    epoll_ctl(epfd, EPOLL_CTL_DEL, fd, NULL);
    close(fd);
}

int main(void) {
    int listen_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    set_nonblock(listen_fd);
    unlink(SOCK_PATH);

    struct sockaddr_un addr = {0};
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, SOCK_PATH, sizeof(addr.sun_path) - 1);
    if (bind(listen_fd, (struct sockaddr *)&addr, sizeof(addr)) == -1) return 1;
    if (listen(listen_fd, 128) == -1) return 1;

    int epfd = epoll_create1(0);
    struct epoll_event ev = { .events = EPOLLIN | EPOLLET, .data.fd = listen_fd };
    epoll_ctl(epfd, EPOLL_CTL_ADD, listen_fd, &ev);

    struct epoll_event events[MAX_EVENTS];
    while (1) {
        int n = epoll_wait(epfd, events, MAX_EVENTS, -1); // 唯一休眠点
        if (n == -1) {
            if (errno == EINTR) continue;
            break;
        }
        for (int i = 0; i < n; i++) {
            int fd = events[i].data.fd;
            if (fd == listen_fd) {
                while (1) {
                    int conn_fd = accept(listen_fd, NULL, NULL);
                    if (conn_fd == -1) {
                        if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                        break;
                    }
                    set_nonblock(conn_fd);
                    struct epoll_event cev = { .events = EPOLLIN | EPOLLET, .data.fd = conn_fd };
                    epoll_ctl(epfd, EPOLL_CTL_ADD, conn_fd, &cev);
                }
            } else {
                char buf[512];
                while (1) {
                    ssize_t r = read(fd, buf, sizeof(buf));
                    if (r > 0) {
                        ssize_t sent = 0;
                        while (sent < r) {
                            ssize_t w = write(fd, buf + sent, (size_t)(r - sent));
                            if (w > 0) sent += w;
                            else if (w == -1 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                                // 生产代码此处把剩余数据入用户态发送队列并临时挂 EPOLLOUT
                                break;
                            } else {
                                close_conn(epfd, fd);
                                break;
                            }
                        }
                    } else if (r == 0) {
                        close_conn(epfd, fd);
                        break;
                    } else {
                        if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                        if (errno == EINTR) continue;
                        close_conn(epfd, fd);
                        break;
                    }
                }
            }
        }
    }
    close(epfd);
    close(listen_fd);
    unlink(SOCK_PATH);
    return 0;
}
```

## 本节自检题与首轮作答对比（2026-12-09）

1. **（阻塞 vs `O_NONBLOCK`）** 单线程 `epoll` 服务端同时服务 1000 个客户端。若 `conn_fd = 7` 保留默认阻塞模式且客户端 7 卡死不再 `read()`，服务端调用 `write(7, buf, 10MB)` 会怎样？改成 `O_NONBLOCK` 为何能避免？
   - **首轮回答**：发送缓冲区写满后服务端无法继续写入，会卡在 `write` 上阻塞死等空位；`O_NONBLOCK` 下写满返回 `-1` 和 `EAGAIN`，线程可以继续运行。
   - **核对结论（通过）**：完全准确。补齐落点：单线程卡在客户端 7 上会连累其余 999 个正常客户端全部停摆。

2. **（`EPOLLOUT` 与背压）** 非阻塞向 `7` 写 100 KB，只写入 20 KB 后收到 `-1 / EAGAIN`：① 剩余 80 KB 放哪儿？靠 `EPOLLOUT` 发空后为何必须立刻摘掉 `EPOLLOUT`？② 若客户端 7 一直不读而上游持续往待发队列灌数据，不做背压会怎样？
   - **首轮回答**：① 放进进程提供的任务/待发队列并挂上 fd 与 80 KB，等 `EPOLLOUT` 触发继续写；写完不摘掉则一旦缓冲区可写就会不停触发 `EPOLLOUT`，但又无数据可写导致死循环。② 数据无法写入，导致写入端报错。
   - **纠偏与结论（2.1 通过，2.2 已纠偏）**：2.1 非常准确。2.2 真实后果不是写入端直接报错，而是**用户态待发队列在堆内存中无限膨胀，最终把服务端进程内存撑爆引发 OOM 崩溃**。

3. **（`epoll` LT vs ET）** 客户端发来 1000 字节，服务端只调用 1 次 `read(7, buf, 400)` 就回到 `epoll_wait`：① LT 和 ET 下下一轮分别怎样？② 使用 ET 必须遵守哪两条铁律？
   - **首轮回答**：① LT 下下一轮 `epoll_wait` 会发现仍有数据可读并唤醒线程继续读；ET 下若客户端不再发新数据（缓冲区无变化），不会再唤醒，剩余数据一直卡着。② fd 必须为非阻塞（否则读空会卡死）；每次唤醒必须循环 `read` 抽干缓冲区直到返回 `-1` 且 `errno == EAGAIN`。
   - **核对结论（通过）**：完全准确。

4. **（唯一休眠点 + `libuv` 线程池）** ① 全 `O_NONBLOCK` + `epoll` 单线程服务端里，唯一主动休眠让出 CPU 的调用是哪一个？② 为什么 `libuv` 不把本地磁盘文件直接放进 `epoll`，而是扔进默认大小为 4 的后台线程池？
   - **首轮回答**：① 文件 I/O 的调用；② 本地磁盘文件读写方早已确认不用缓冲区，`epoll` 的内核缓冲太耗性能。
   - **纠偏与结论（已纠偏并补齐完整模型）**：① 全非阻塞 + `epoll` 单线程服务端**唯一主动休眠点是 `epoll_wait()`**；② 磁盘文件**有**内核缓冲区（Page Cache），`epoll` 也不存数据缓冲——真正原因是 Linux `epoll` 仅支持就绪通知模型而直接拒收普通磁盘文件（`EPERM`），且 `O_NONBLOCK` 对普通文件无效，页缓存未命中时 DMA 读盘必然阻塞当前线程，因此 `libuv` 用后台线程池替主线程扛阻塞。纠偏后学生已独立完整复述 DMA + 硬件中断 + 调度唤醒链路，以及 `poll`/`epoll` 与 fd 自身等待队列的对象归属。

## `poll` 与 `epoll` 专项复习与闭卷自测（2026-12-10）

### 一、关键机制补强

1. **`poll` 的内核两段分工与阻塞/唤醒的 PCB 本质**：
   - 网卡硬件中断响起时，CPU 上当前运行的往往是另一个不相关进程（页表不同），因此**内核中断处理代码**只把数据放入 socket 缓冲，并顺着 fd 等待队列把目标线程的 **`task_struct->state`（PCB 状态）** 从 `TASK_INTERRUPTIBLE`（`blocked`）改为 `TASK_RUNNING`（`ready`）放回运行队列，随后立即结束中断。
   - 所谓“阻塞”的本质就是改自己的 PCB 状态为休眠并调 `schedule()` 从 CPU 运行队列摘出（暂停在 `do_poll()` 循环里的 `schedule()` 这一行，寄存器与内核栈快照保存在 PCB 中）；等调度器重新分配 CPU 并切回该进程页表后，线程从 `schedule()` 返回，**自己在 `poll()` 下半段重扫全部 N 项 `fds[]` 填 `revents`、拆除所有等待队列（`poll_freewait`），再把包含全部 N 项的 `fds[]` 拷回用户态**（函数仅返回就绪计数，用户态须再次遍历整张表）。
2. **缓冲区已空，为何 LT 下 EOF 仍持续触发 `EPOLLIN`**：
   - 内核判定 `EPOLLIN` 的逻辑是 **`接收缓冲区字节数 > 0 || 对端写端已关闭（EOF 状态位为真）`**。EOF 不是会被 `read()` 读走消失的字节，而是永久保持为真的状态标志位；因此只要不 `epoll_ctl(DEL)`（或摘除 `EPOLLIN`）且不 `close(fd)`，LT 每轮复核后半句恒成立，必致 CPU 100% 空转。
3. **选型边界与多进程陷阱**：
   - **少量 fd（如个位数）且临时等待**：`poll` 只需 1 次系统调用、遍历极轻，起步开销低于 `epoll`；但新代码应弃用 `select`——其 `fd_set` 位图上限固定 `1024`，一旦 fd 编号 `>= 1024`（如 `1025`），传给 `FD_SET` 会直接数组越界踩踏内存。
   - **多进程服务**：必须**先 `fork()` 再让每个子进程各自 `epoll_create1()`**；若先建实例再 `fork()`，各子进程各自新开的同名 fd（如进程 A、B 各自的 `fd = 7`）注册进共享 `epoll` 后，被唤醒的进程拿着 `data.fd = 7` 去 `read` 会读串到毫不相干的文件或触发 `EBADF`。
   - **扩展机制定位**：`kqueue`（macOS/BSD 版就绪模型）、`IOCP`（Windows 完成模型，留待 `libuv` `src/win` 源码对照）、`io_uring`（Linux 新一代完成模型，留作后期深造）。

### 二、6 题专项闭卷自测与复盘对比（首轮 75~80 分 → 追问补答后 90~92 分）

1. **`poll` 的中断/线程分工与返回值**（1000 个 fd，仅 666 号来数据）
   - **首轮回答**：网卡触发中断后，内核发现 666 号有数据，遍历并写入 `revents`、将线程从 `blocked` 转 `ready`、拆除等待队列并打包 `fds` 返回给线程；函数返回 `1`，用户态需遍历 `fds` 找 `revents` 非零项。
   - **纠偏与巩固**：返回 `1` 与用户态遍历正确；明确拆清内核前后两段——**中断代码只标 PCB 为 `ready`**，重扫全部 `1000` 项 `fds[]`、拆等待队列、将**全部 `1000` 项**拷回用户态均由目标线程拿到 CPU 后在 `poll()` 下半段完成。追问中已打通 PCB（`task_struct`）与 `schedule()` 暂停恢复机制。
2. **`select` vs `poll` vs `epoll` 选型**（临时等 3 个 socket）
   - **首轮回答**：`poll` 仅个位数 fd 时全量遍历开销可忽略，而 `epoll` 需维护红黑树与 `ep_poll_callback` 回调，起步开销反而更大；`select` 位图上限 `1024`，超出放不进去。
   - **核对结论（通过）**：完全正确。补充：`1025` 传给 `FD_SET` 不仅放不进去，在 C 中会直接越界踩坏内存。
3. **`epoll` 等待队列归属与回调链**
   - **首轮回答**：`sock_fd` 的等待队列属于 fd 自身；`ep_poll_callback` 将对应 `epitem` 放入 `epoll` 就绪队列。
   - **核对与补全**：归属和第一动作准确；补全 `ep_poll_callback` 的第二动作（检查 `epoll` 实例等待队列，将休眠主线程标为 `ready` 唤醒），以及 `epoll_wait` 仅复核并拷回就绪链表中的活跃项、无需重扫全部 1000 项。
4. **`epoll` 实例生命周期与多进程 `fork` 顺序**
   - **首轮回答**：`epoll_create1()` 只需调 1 次，`epoll_wait()` 在 100 万次请求中反复复用；第 ② 问初答漏答，随后**独立补答**：每个进程须各自维护独立 `epoll`，若共享一个 `epoll` 且各进程独立持有各自 `fd = 7`，注册进去后分不清听谁的。
   - **核对结论（通过）**：补答极其精准，直接命中跨进程 `fd = 7` 串号/错读根因；结论为必须**先 `fork()` 再各自 `epoll_create1()`**。
5. **LT 两大 100% CPU 空转坑与 ET 铁律**
   - **首轮回答**：忘掉 LT 下 EOF 空转坑；准确答出 `EPOLLOUT` 发空后不取消订阅导致持续通知空转；ET 剩 600 字节不再发新数据将永久沉睡，两条铁律为非阻塞（误拼为 `NO_NOBLOCKED`）与唤醒后循环抽干缓冲区。
   - **纠偏与巩固**：补回 LT EOF 空转根因（`buf_len > 0 || 对端已关(EOF 永久状态位)`）；校准常量拼写 **`O_NONBLOCK`** 与抽干停止条件（`read` 返回 `-1` 且 `errno == EAGAIN`）。
6. **普通文件 `EPERM` 与 `eventfd` 唤醒原因**
   - **首轮回答**：普通文件加进 `epoll` 报错 `EPERM`，因本地文件读写来源去向确定（始终就绪），真正耗时在 DMA 搬运、线程阻塞等待，放进 `epoll` 会一直通知就绪；后台线程用 `eventfd` 是因主线程睡在 `epoll_wait` 处，须靠注册在 `epoll` 里的可读 fd 唤醒。
   - **核对结论（通过）**：完全准确。

### 三、OS06 十条随身闪记卡

1. **本机 IPC**：`pipe`（亲缘单向 64 KB） / `socketpair`（亲缘全双工，`fork` 继承 fd 表） / 命名域 socket（无血缘一对多，路径是门牌、数据不落盘，支持 `SCM_RIGHTS` 传 fd） / 共享内存 + 信号量（零拷贝但必配 P/V）。
2. **门卫 vs 包间**：`socket → bind → listen`（`listen_fd`）→ `accept` 领出独立 `conn_fd`；`close(listen_fd)` 不断已有 `conn_fd`，新客报 `ECONNREFUSED`；崩溃残留 `.sock` 路径报 `EADDRINUSE`；fd 耗尽报 `EMFILE`。
3. **`close` vs `shutdown`**：`close` 只减本进程引用计数并释放 fd 编号；`shutdown(SHUT_WR)` 无视引用数直接关底层写方向（但仍须最后 `close`）。
4. **流 vs 报**：`SOCK_STREAM` 无边界、短读不丢字节留缓冲；`SOCK_DGRAM` 按条收、短 `buf` 截断丢尾巴。
5. **`O_NONBLOCK` 与唯一休眠点**：`write()` 成功只代表进了内核缓冲；`O_NONBLOCK` 下空/满返 `-1 / EAGAIN`，全程序唯一主动休眠点只有 `epoll_wait()`。
6. **`EPOLLOUT` 与背压**：遇 `EAGAIN` 入用户态队列 → 临时挂 `EPOLLOUT` → 发空立刻摘（防 LT 空转）；不设水位反压会撑爆堆内存 OOM。
7. **LT / ET 与 EOF**：LT 判定 `缓冲非空 || 对端已关(EOF 状态位)`，读到 `0` 不 `DEL/close` 必 100% 空转（`DEL` ≠ `close`）；ET 只在跳变时通知 1 次，必守 `O_NONBLOCK` + 循环抽到 `EAGAIN`。
8. **磁盘文件 & `eventfd`**：普通文件始终就绪，`epoll` 拒收报 `EPERM`，真正阻塞是 Page Cache 未命中时的 DMA 读盘 → `libuv` 用后台线程池（默认 4 线程）；条件变量叫不醒睡在 `epoll_wait` 的主线程，靠 `eventfd`（1 fd + 8 字节计数器）写入时同步调 `ep_poll_callback` 唤醒。
9. **阻塞/唤醒本质**：改 PCB（`task_struct->state`）为休眠 + `schedule()` 摘出运行队列；唤醒 = 顺着 fd 自身等待队列把 PCB 标回 `ready` 放回运行队列，目标线程拿到 CPU 切回页表后自己跑下半段。
10. **选型与多进程**：少量 fd `poll` 更轻，大量长期用 `epoll`（弃 `select` 防 1024 越界）；多进程必先 `fork()` 再各自 `epoll_create1()`。

## 续学位置

本节证据为口头推演、4 题盲测纠偏与参考代码阅读。至此 **OS06（I/O 与事件机制）核心理论已完整收尾**。下一课正式进入 **OS07 网络路径（TCP 三次握手与全/半连接队列、四次挥手与 `TIME_WAIT`/`CLOSE_WAIT`、收发缓冲区、流量与拥塞控制、慢读与断连）**；完成 OS07 理论后，待本地 Linux 环境搭好直接以完整真实应用（如迷你高性能 HTTP/事件循环引擎或迷你 PM2）驱动实战固化。
