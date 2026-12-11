# F03 隔离、权限与限额（OS08）：`clone`、`namespace`、`cgroups` 与 `capabilities`

2026-12-11。本节完成 OS08 核心理论推演与 4 题闭卷复盘，从 Linux `task_struct` 出发，把进程/线程/容器的统一创建模具 `clone()`、命名空间二级指针 `nsproxy`、`cgroups v2` 三大内核拦截点，以及 `capabilities` 细粒度权限完整打通。

## 一、`clone()`：造进程、线程与容器的同一台内核模具

Linux 将“创建新执行流”统一收口到 `clone()`（内核核心 `kernel_clone()` → `copy_process()`，现代扩展版为使用结构体的 `clone3()`）。glibc 封装签名如下：[clone(2)](https://man7.org/linux/man-pages/man2/clone.2.html)

```c
int clone(int (*fn)(void *), void *stack, int flags, void *arg, ...
          /* 可选: pid_t *parent_tid, void *tls, pid_t *child_tid */);
```

- **4 个核心参数**：`fn`（入口函数）、`stack`（用户态栈顶高地址；底层 `SYS_clone` 传 `NULL` 表示沿用 COW 原栈）、`flags`（按位或控制共享/隔离/退出信号）、`arg`（`void *` 上下文）。可选参数 `parent_tid`/`child_tid`/`tls` 主要供 `pthread` 库实现 `pthread_join` 与每线程独立 `errno` 等线程局部存储。
- **内核 4 步流程**：① 分配新 `task_struct` 与独立内核栈；② 按 `flags` 逐个器官决定共用、复制还是新建隔离；③ 分配唯一编号并挂入进程树与 `cgroup`；④ 将新 `task_struct->state` 标为 `TASK_RUNNING`（`ready`）塞入 CPU 运行队列。
- **三组关键 `flags` 与三类产物对照**：
  - **资源共享组（线程）**：`CLONE_VM`（页表）、`CLONE_FILES`（fd 表）、`CLONE_SIGHAND`（信号表）、`CLONE_FS`（`cwd`/`umask`）、`CLONE_THREAD`（共享 `tgid`）。
  - **隔离新建组（容器）**：`CLONE_NEWPID`、`CLONE_NEWNET`、`CLONE_NEWNS`（挂载树）、`CLONE_NEWUTS`、`CLONE_NEWIPC`、`CLONE_NEWUSER`、`CLONE_NEWCGROUP`。
  - **最低 8 位**：退出通知信号（如 `fork()` 必带 `SIGCHLD`，线程为 `0`）。

| 上层动作 | 底层 `clone()` 关键 `flags` | 最终产物 |
| --- | --- | --- |
| **`fork()`** | 不勾共享开关，不勾 `CLONE_NEW*`，带 `SIGCHLD` | 独立新进程（页表 COW、fd 表复制、新 PID） |
| **`pthread_create()`** | 勾选 `CLONE_VM \| CLONE_FILES \| CLONE_SIGHAND \| CLONE_THREAD` + 传新 `stack` | 同进程新线程（共享页表/fd 表/`tgid`，独享栈与寄存器） |
| **启动容器（`runc` / Docker）** | 不勾 `CLONE_VM` + 勾选全套 `CLONE_NEW*` | 容器进程（独立进程 + 独立命名空间视图） |

## 二、`namespace`、`nsproxy` 二级指针与 `setns`

`namespace` 不复制内核，而是把原本内核里的“全局单份资源表”改造成**按进程 `task_struct->nsproxy` 指向的多份独立结构体**。每次系统调用进内核，内核只查和改 `current->nsproxy` 指向的那一份表。

- **指针字段 vs 结构体对象（默认共享）**：每个 `task_struct` 都有 `nsproxy` 指针字段，但所指对象按引用计数共享——宿主机几百个普通进程全部指向内核全局唯一的 **`init_nsproxy`**；启动新容器时才新建 `nsproxy_A`，容器内部再 `fork` 出的子进程或 `docker exec` 进来的进程共用同一份 `nsproxy_A`。
- **二级指针实现“部分隔离、部分共享”（K8s 同 Pod 原理）**：`nsproxy` 本身只是一个装指针的盒子，底层每个命名空间对象独立存在且各自计数。同 Pod 的容器 A、B 各有独立的 `nsproxy` 与 `mnt_ns`/`pid_ns`（文件系统与进程树隔离），但各自的 `net_ns` **指向同一个 `struct net`**，从而共用网卡、IP 和端口表，可直接用 `localhost` 互通：

```text
容器 A (nsproxy_A)                              容器 B (nsproxy_B)
┌──────────────────────┐                        ┌──────────────────────┐
│ mnt_ns ──▶ [镜像A目录]│                        │ mnt_ns ──▶ [镜像B目录]│ ← 各自独立
│ pid_ns ──▶ [PID树 A] │                        │ pid_ns ──▶ [PID树 B] │ ← 各自独立
│ net_ns ─────────┐    │                        │    ┌───────── net_ns │ ← 指向同一个!
└─────────────────┼────┘                        └────┼─────────────────┘
                  ▼                                  ▼
             ┌──────────────────────────────────────────┐
             │      同一个 struct net (引用计数 = 2)      │ ← 共用网卡、IP 与端口表
             └──────────────────────────────────────────┘
```

- **4 个典型命名空间内核机制**：
  1. **`UTS namespace`**：主机名放入独立 `uts_namespace` 结构体，各自读写互不干扰。
  2. **`Network namespace`**：网卡链表、路由表、`iptables` 规则和 TCP/UDP 端口哈希表打包进独立 `struct net`；不同容器调 `bind(80)` 写进不同端口哈希表，互不报 `EADDRINUSE`。
  3. **`PID namespace`（树形嵌套 + 多层编号数组）**：每个进程的 `struct pid` 存有按层级记录的数组 `numbers[]`（如容器内 `nginx` 在第 0 层宿主机记为 `23456`，在第 1 层容器记为 `1`）。上层宿主机可向下看见并 `kill` 容器进程，下层容器查不到也摸不到宿主机进程。
  4. **`Mount namespace`**：挂载关系树打包进 `mnt_namespace`，配合 `OverlayFS`（只读镜像层 + 写时复制可写层）与 `pivot_root` 替换根目录 `/`，使容器内路径解析完全触不到宿主机磁盘。
- **命名空间三剑客**：`clone(CLONE_NEW*)`（生新进程同时建新空间）、`unshare()`（当前进程自己单开新空间）、**`setns(ns_fd, nstype)`**（让已存在进程加入别人建好的空间）。`docker exec -it 容器A bash` 的本质就是打开 `/proc/<宿主机PID>/ns/*` 并逐个调 `setns()` 把 `bash` 进程的 `nsproxy` 切到容器 A，再 `execve("/bin/bash")`。[setns(2)](https://man7.org/linux/man-pages/man2/setns.2.html)

## 三、容器启动 5 步真相与容器 vs 虚拟机（VM）

`docker run --memory=512m -p 8080:80 nginx` 在宿主机上的真实 5 步：
1. `clone(CLONE_NEW*)` 建出普通宿主机进程（如 `PID = 23456`，容器内看是 `PID = 1`）；
2. `OverlayFS` 叠加只读镜像层与专属可写层，`pivot_root` 在独立 `mnt_namespace` 中切换根目录 `/`；
3. `Network namespace` 配 `veth pair` 虚拟网线一头进容器 `eth0`、一头接宿主机 `docker0` 网桥，通过 `iptables`/NAT 转发 `8080 -> 80`；
4. 在 `/sys/fs/cgroup/` 建分组目录，写入 `memory.max`/`cpu.max` 并将宿主机真实 `PID = 23456` 写入 `cgroup.procs`；
5. 裁剪危险 `capabilities` 后调用 `execve("/usr/sbin/nginx")` 替换为业务程序。

- **容器 vs VM 的本质边界**：容器没有独立内核，启动只需几十毫秒、开销极小；但正因**所有容器共享同一个宿主机 Linux 内核**，进程发出的系统调用直接打在宿主机内核上，一旦宿主机内核出现提权漏洞就可能引发**容器逃逸**，安全隔离天然弱于拥有独立 Guest 内核 + CPU 硬件虚拟化（Hypervisor）的虚拟机（公有云多租户跑不可信代码常因此选用 Firecracker / Kata 微虚拟机）。

## 四、`cgroups`（cgroup v2）底层结构与三大拦截点

现代 Linux（如 Rocky 9）默认采用统一单棵目录树的 **cgroup v2**（`/sys/fs/cgroup/` 伪文件系统，区别于老版 v1 按资源分多棵树）。每个 `task_struct` 挂有指向所属 cgroup 节点的指针，子进程与线程**自动继承**父分组且消耗逐级汇总到父目录。

内核把限额拦截直接埋在三条核心路径中：
1. **内存限额（`memory`，埋在缺页分配物理页路径）**：分配匿名页或页缓存时记账 `memory.current`；一旦触碰 `memory.max`，先尝试仅回收本组干净页缓存，仍不足则触发**局部 OOM Killer** 仅强杀本组最吃内存进程（发 `SIGKILL`，退出码 **`137 = 128 + 9`**），宿主机不受影响。
2. **CPU 限额（`cpu`，埋在内核调度器）**：`cpu.max = 50000 100000`（`quota / period`）表示每 100 ms 最多分配 50 ms 时间片（0.5 核）；周期配额烧光后**即使宿主机有空闲核也会强制限流（Throttling）**，等到下个 100 ms 周期再恢复；`cpu.weight` 则仅在 CPU 争抢时按权重分配。
3. **进程数限额（`pids`，埋在 `clone()` 入口）**：`pids.current` 达到 `pids.max` 时，`clone()` 直接返回 `-1 / EAGAIN`，锁死 `fork` 炸弹。

## 五、Linux 权限模型、`capabilities` 与容器跑 Node.js 两坑

- **传统权限**：进程 `task_struct->cred` 存 `UID`/`GID`（`UID = 0` 为 `root`），内核将其与目标文件/目录 inode 的 3 组 `rwx` 对比，无权返回 `-1 / EACCES`。**目录的 `x` 权限是进入/穿越权限**，父目录缺 `x` 则内部文件即使 `777` 也无法打开。
- **`capabilities`（把 `root` 万能钥匙拆成 40 多把单功能小钥匙）**：存在进程 `cred` 位图中，遵循最小权限原则避免漏洞扩散为整机 root。常见钥匙：`CAP_NET_BIND_SERVICE`（仅允许绑定 `< 1024` 端口如 80/443）、`CAP_NET_RAW`（`ping` 发 ICMP 包）、`CAP_KILL`、`CAP_SYS_ADMIN`（严控）。[capabilities(7)](https://man7.org/linux/man-pages/man7/capabilities.7.html)
- **给普通用户 `node` 进程单发 `CAP_NET_BIND_SERVICE` 的 3 种常用方式**（运行中可用 `grep Cap /proc/<PID>/status` 查验）：
  - 单机贴文件：`sudo setcap 'cap_net_bind_service=+ep' "$(readlink -f "$(which node)")"`（撤销 `setcap -r`）；
  - 生产服务推荐（`systemd` 单元）：配置 `User=node-lab`、`AmbientCapabilities=CAP_NET_BIND_SERVICE`、`CapabilityBoundingSet=CAP_NET_BIND_SERVICE`；
  - 容器最小权限：`docker run --user 1000:1000 --cap-drop=ALL --cap-add=NET_BIND_SERVICE ...`。
- **容器里跑 Node.js 最常踩的两个线上坑**：
  1. **OOM 137 突杀**：`namespace` 不隔离 `/proc/meminfo`，容器内常看到宿主机完整内存；需为堆外 `Buffer` 与 C++ 内存留足余量（如 512 MB 容器配 `--max-old-space-size=320`）。
  2. **按宿主机核数过度 `fork`**：`/proc/cpuinfo` 暴露宿主机核数（如 64 核），在 2 核容器里照 `os.cpus().length` 盲起 64 个 `cluster` 进程会瞬间引发 OOM 137 与剧烈 CPU 限流；应改用感知 cgroup 的 **`os.availableParallelism()`** 或环境变量。

```text
宿主机上每一个容器进程（普通 task_struct）身上的三把核心挂钩：
  ├── nsproxy  ──▶ namespace（能看见什么：PID / 挂载树 / 网络表 / 主机名 / IPC）
  ├── cgroups  ──▶ cgroup v2（能用多少硬件：memory / cpu / pids / io 硬限额）
  └── cred     ──▶ UID/GID + capabilities（能干什么特权：40 多把细粒度小钥匙）
```

## OS08 闭卷自检题与作答复盘（2026-12-11）

1. **`clone()` 造普通进程、线程、容器的 `flags` 核心区别**
   - **首轮作答**：一开始卡在具体英文宏名；放开宏名后按中文语义理清：普通进程不共享页表/fd 表且沿用命名空间；线程共享页表/fd 表/信号表/`tgid`；容器页表/fd 表独立且勾选新建命名空间开关。
2. **`namespace`、`nsproxy` 二级指针与 `setns`**
   - **首轮作答**：① 容器 A/B 各自独立 `nsproxy` 指向不同网络命名空间故 `bind(80)` 不报错，PID 命名空间独立且各有进程树；② K8s 同 Pod 容器各自独立 `nsproxy`，但内部指向网络的指针指向同一份 `struct net`，可用 `localhost` 互通；③ `docker exec` 依靠 `setns` 让 `bash` 钻进容器 A。
   - **核对结论（满分）**：全部准确。
3. **`cgroups` 满额处理与 Node.js 容器两坑**
   - **首轮作答**：① 内存超上限触发 OOM Killer 报 `137`，CPU 超上限暂停运行等待时间片释放；② 64 核宿主机给 2 核 512 MB 容器按 `os.cpus().length` 盲起会直接爆炸触发 OOM Killer。
   - **核对与微调（通过）**：核心准确；精准措辞微调为“CPU 周期配额用完后强制 Throttling 限流，等待下个周期（如 100 ms）重新发放配额”，并同步记住 CPU 限流引发的延迟飙升。
4. **`capabilities` 与容器 vs VM**
   - **首轮作答**：① 只需要绑定端口不需要其他特权，为了安全起见；② 对“容器安全隔离天然弱于 VM”尚无直观体感。
   - **核对与补强**：4.1 准确；4.2 补齐“共享同一个宿主机 Linux 内核（300+ 系统调用攻击面，内核提权漏洞可致容器逃逸）” vs “VM 独立 Guest 内核 + CPU 硬件虚拟化 Hypervisor 隔离”的本质差异。

## 续学位置

至此 **F03 操作系统主线的 OS00 ~ OS08（全部 9 个基础到生产核心单元）理论主干已圆满收官**（OS09 xv6 教学内核与 Linux 内核修改保留作长期深造）。下一步可任选两条线推进：
1. 在搭好本地 Linux 环境（WSL2 / VM Rocky 9）后，直接开工一个**完整真实应用**（迷你高性能 HTTP/事件循环服务器或迷你 PM2）把 OS00~OS08 全部焊成实战肌肉记忆；
2. 同步或先行切入 **L 阶段（`libuv` API 与事件循环核心机制）**，正式在 OS 地基上起高楼。
