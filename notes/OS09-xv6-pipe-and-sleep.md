# OS09（三）：`xv6-riscv` 管道（`pipe.c`）与阻塞唤醒防丢失（`sleep`/`wakeup`）

整理日期：2026-12-16。  
状态：纯源码逐行拆解与多核并发竞态推演（已读通 `pipe.c` 全部 143 行及 `proc.c` 中 `sleep_prepare`/`sleep`/`wakeup`）；尚未在 Linux/QEMU 中编译或 GDB 实测。

- **源码学习仓库**：[xv6-riscv（个人 Fork）](https://github.com/kiliaosi/xv6-riscv)（fork 自官方 [MIT xv6-riscv](https://github.com/mit-pdos/xv6-riscv)，上游基线 commit `fa2ddcb7ca87a77af579380a6eafd5aff163b44f`，覆盖 `kernel/pipe.c`（L1–143）与 `kernel/proc.c`（L546–595））。

## 1. `struct pipe` 与 `pipealloc()`：零位运算纯 C 创建管道

```c
#define PIPESIZE 512

struct pipe {
  struct spinlock lock; // 自旋锁：保护环形缓冲与计数器
  char data[PIPESIZE];  // 512 字节环形缓冲区（下标按 % PIPESIZE 回绕）
  uint nread;           // 累计已读字节数（空：nread == nwrite）
  uint nwrite;          // 累计已写字节数（满：nwrite == nread + PIPESIZE）
  int readopen;         // 读端是否存活（1/0）
  int writeopen;        // 写端是否存活（1/0）
};
```

- **`pipealloc(struct file **f0, struct file **f1)`（`pipe.c:22-56`）**：
  - 分配两个 `struct file`（`f0` 只读、`f1` 只写），调用 `kalloc()` 批 1 块 4 KB 页存放 `struct pipe` 并让双端 `->pipe` 同时指向它；任意一步失败走 `goto bad` 逐层回滚清理。
  - **二级指针复盘**：C 语言传参均为值拷贝；返回值已被 `0 / -1` 占用，传入调用方指针变量自己的地址（`&rf, &wf`），函数内 `*f0 = filealloc()` 才能真正修改外部指针的指向。

## 2. `piperead()`、`pipewrite()` 与 `pipeclose()` 行为对比

- **`piperead(pi, addr, n)`（`pipe.c:111-143`）**：
  - 持 `pi->lock` 检查 `while (n > 0 && pi->nread == pi->nwrite && pi->writeopen)`：缓冲空且写端仍开着才休眠等待；若写端已关（`writeopen == 0`）则直接跳过循环并因 `nread == nwrite` 立刻返回 `0`（**EOF**）。
  - 循环拷贝最多 `n` 字节，每次用 `copyout(pr->pagetable, pr->sz, addr + i, &ch, 1)` 跨用户页表安全写入用户区；一旦 `nread == nwrite` 立刻 `break` 返回（**短读 Short Read**，有多少给多少，不死等凑满 `n`），随后 `wakeup(&pi->nwrite)` 唤醒写端。
- **`pipewrite(pi, addr, n)`（`pipe.c:76-109`）**：
  - 若 `readopen == 0` 或进程被杀，立刻放锁返回 `-1`（Broken Pipe）；
  - 与 `piperead` 不同，外层 `while (i < n)` 会**力争写完整个 `n` 字节**：写满 512 字节（`nwrite == nread + PIPESIZE`）时先 `wakeup(&pi->nread)` 叫读端搬货，再自己休眠等空位，醒来继续写完剩余字节（每字节经 `copyin` 从用户页表拷入）。
- **`pipeclose(pi, writable)`（`pipe.c:58-74`）**：
  - 关写端置 `writeopen = 0` 并 `wakeup(&pi->nread)`（让读端醒来收 EOF）；关读端置 `readopen = 0` 并 `wakeup(&pi->nwrite)`（让写端醒来返 `-1`）；
  - 当 `readopen == 0 && writeopen == 0` 时销毁管道：**必须先 `release(&pi->lock)` 再 `kfree(pi)`**，因为自旋锁 `pi->lock` 就住在 `pi` 这块 4 KB 页内，先 `kfree` 会涂满垃圾 `1` 导致放锁 UAF。

## 3. 多核核心深挖：`sleep_prepare` / `sleep` / `wakeup` 如何封死「丢失唤醒」

### 3.1 为何必须「锁内 `sleep_prepare` → 放管道锁 → `sleep()`」

- 若反过来先 `release(&pi->lock)` 再登记等待频道：两步之间 1 纳秒内，另一核写进程可能抢锁写完数据并调用 `wakeup(&pi->nread)`（因读进程尚未挂牌而喊空），随后读进程才休眠，造成**丢失唤醒（Lost Wakeup）**永久睡死。
- `xv6` 解法：仍在管道锁内先调用 `sleep_prepare(&pi->nread)` 往自己 PCB 挂上频道暗号 `p->chan = &pi->nread`，再放 `pi->lock`，进入 `sleep()` 后复查 `if (p->chan != 0)`：若放锁后写进程抢先 `wakeup`，`wakeup` 已将 `p->chan` 擦成 `0`，读进程看到 `p->chan == 0` 直接跳过 `sched()` 不睡！

### 3.2 进阶竞态追问：如果 `sleep()` 检查完 `p->chan != 0` 后、改成 `SLEEPING` 前被打断或被另一核摘牌怎么办？

看 `proc.c:562-595` 真源码：靠进程自己的 PCB 自旋锁 **`p->lock`** 一锁双杀！

```c
// sleep()（核 0）                      // wakeup()（核 1）
acquire(&p->lock);   // 关本核中断！    acquire(&p->lock);   // 抢同一把 PCB 锁！
if (p->chan != 0) {                    if (p->chan == chan) {
  p->state = SLEEPING;                   p->chan = 0;
  sched(); // 抱 p->lock 切进调度器，     if (p->state == SLEEPING)
           // 由 scheduler() 立刻代放！     p->state = RUNNABLE;
}                                      }
release(&p->lock);                     release(&p->lock);
```

1. **防本核打断**：`acquire(&p->lock)` 内部调用 `push_off()` 关死核 0 中断，不会在检查后被中断切走；
2. **防核 1 半路摘牌**：核 1 调 `wakeup()` 必须先抢到同一把 `p->lock`，被挡在门外自旋干等，直到核 0 改完 `SLEEPING` 并通过 `sched()` 离开 CPU、由 `scheduler()` 立刻代为 `release(&p->lock)` 后，核 1 才冲进来看到 `p->state == SLEEPING` 并稳稳将其改回 `RUNNABLE`！

### 3.3 教学 `xv6` vs 生产 `Linux`：`wakeup()` 遍历策略

- `xv6` 的 `wakeup()` 直接 `for (p = proc; p < &proc[NPROC]; p++)` 全表扫描——因教学内核写死 `NPROC = 64`，扫 64 格仅几微秒且省去了每个资源维护独立链表的复杂度。
- 真实 Linux 动辄数万并发线程，绝不能 $O(N)$ 扫全局进程表，因此每个资源对象（socket/pipe/futex）自带专属 **等待队列（`wait_queue`）**，仅 $O(1)$ 唤醒挂在该资源上的少数等待者（直接衔接 OS06 `epoll` 与 `ep_poll_callback`）。

## 4. 2026-12-17 延伸思辨与 `proc.h` 起步

- **`pipe` 为何必须给 2 个单向 fd 而不能只给 1 个双向 fd**：
  1. **EOF 触发**：单 fd 共享读写时，写端关闭后读端自身仍握着可写 fd，导致 `writeopen` 永不归零、读端永久卡死；拆成 `fd[0]` 只读 + `fd[1]` 只写后，读端关写口、写端一 `close` 即触发 `writeopen == 0` 精确发出 EOF；
  2. **单缓冲防串货**与 **Shell `dup2` 一进一出权限隔离**；
  3. 若确实永远不需要关写端发 EOF 且双方约定单向角色，单 fd 方案（形象称作“桶”）技术上可行——真实 Linux 用来跨线程唤醒 `epoll_wait` 的 **`eventfd()`** 正是基于此思路把 self-pipe 的 2 个 fd 精简成了 1 个 fd。
- **为何 `wakeup(&pi->nread)` 拿成员地址当暗号 `chan`**：`chan`（`void *`）从不被解引用，纯借内存地址“全机唯一且同一 `struct pipe` 内 `nread`/`nwrite` 地址相差 4 字节”的天然特性，零成本同时隔离多根管道与同一管道的读/写双频道。
- **隔空贯通真实 Linux `epoll` 锁设计**：由 `xv6` 的关中断自旋锁推导出真实 Linux `fs/eventpoll.c` 同样使用两把关中断自旋锁（`spin_lock_irqsave`，等价 `acquire` + `push_off`）：① `fd` 自身等待队列头上的 `wq_head->lock`（防 `epoll_ctl(ADD)` 与网卡硬件中断 `wake_up` 撞车或本核自死锁）；② `epoll` 实例保护 `rdllist` 的自旋锁。
- **OS09 第 3 站起步（`proc.h`）**：完成 `struct cpu`（`proc`/`context`/`noff`/`intena`）、`enum procstate`（6 状态）与 PCB `struct proc` 全字段对应；厘清进程为何保留两份寄存器快照——`p->trapframe`（31 寄存器，用于用户态 ↔ 内核态不可预测中断/系统调用）vs `p->context`（14 寄存器 `ra`/`sp`/`s0~s11`，用于内核态内主动调用 `swtch()` 切入/切出 `scheduler()`）。
