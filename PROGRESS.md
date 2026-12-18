# 学习进度

状态约定：`[ ]` 未开始、`[~]` 正在进行、`[x]` 已通过验收。只有产物和口头检查都完成才标记通过。

## F：基础

- [x] F00 环境、编译与证据链
- [x] F01 C 最小集
- [x] F02 C++ 最小集
- [~] F03 操作系统深入学习主线（OS00~OS08 全 9 章理论已完结；OS09 [个人 Fork `xv6-riscv`](https://github.com/kiliaosi/xv6-riscv) 已完整通读 `kalloc.c`、`vm.c` 全 521 行、`spinlock.c`、`pipe.c` 与 `proc.c` `sleep`/`wakeup` 防丢失唤醒）
- [ ] F-GATE 基础闸门

## L：libuv API

- [~] L01 loop 与运行模式
- [ ] L02 handles 与 requests
- [ ] L03 loop phases 与 watcher
- [ ] L04 文件系统与线程池
- [ ] L05 stream、TCP 与背压
- [ ] L06 Pipe、TTY、UDP、DNS
- [ ] L07 进程、信号、线程与同步原语
- [ ] L08 错误、指标与资源清理
- [ ] L-GATE 独立 libuv 服务

## LS：libuv 源码

- [ ] LS01 公共模型与宏展开
- [ ] LS02 `uv_run()` 主循环
- [ ] LS03 Linux poll backend
- [ ] LS04 timer 与队列结构
- [ ] LS05 threadpool 与 fs
- [ ] LS06 TCP 完整调用链
- [ ] LS-GATE libuv trace 修改与测试

## V：V8 API

- [ ] V01 Platform、初始化与 Isolate
- [ ] V02 handles 与 GC 安全引用
- [ ] V03 Context、Realm 与脚本执行
- [ ] V04 C++ ↔ JavaScript binding
- [ ] V05 Promise、微任务与宿主职责
- [ ] V06 ArrayBuffer、BackingStore 与外部内存
- [ ] V07 GC、内存约束与 snapshot
- [ ] V08 Inspector 与完整 embedder
- [ ] V-GATE 独立 V8 shell

## VS：V8 源码

- [ ] VS01 获取、构建与源码地图
- [ ] VS02 API 入口
- [ ] VS03 对象模型与属性访问
- [ ] VS04 parser、bytecode 与 Ignition
- [ ] VS05 编译层级与反优化
- [ ] VS06 heap 与 GC
- [ ] VS07 builtins、Promise 与 microtasks
- [ ] VS-GATE V8 纵向追踪报告

## N：Node.js

- [ ] N01 启动路径与核心对象
- [ ] N02 binding 机制
- [ ] N03 Node 事件循环
- [ ] N04 `fs` 纵向切片
- [ ] N05 timers、net、stream 与 HTTP
- [ ] N06 模块系统与执行上下文
- [ ] N07 Worker、线程池与多 Isolate
- [ ] N08 async context 与可观测性
- [ ] N09 内存与性能诊断
- [ ] N10 编译、测试和修改 Node
- [ ] N-GATE Node 全链路追踪

## E：专家化项目

- [ ] E01 Native addon
- [ ] E02 可靠任务系统
- [ ] E03 mini-node
- [ ] E04 首个上游贡献

## F03 目标调整（2026-10-30）

用户明确将操作系统从最小集升级为深入掌握的长期主线。以 Linux 为主要实现与诊断对象，原生 Windows 做机制对照；课程覆盖硬件/内核边界、进程与调度、虚拟内存、并发同步、文件系统、I/O、网络、隔离与内核实现。路线和验收见 [OS_STUDY_PLAN.md](docs/OS_STUDY_PLAN.md)。

- 验收按机制理解、独立实现、故障诊断、源码修改与回归证据分别记录。
- F02 于 2026-11-02 通过验收，随后从系统调用边界开始 F03。当前状态见下方 F03 进度。
- 保留 libuv、V8、Node 后续目标，以真实运行时问题持续深化 OS；学习周期按验收调整。

## F01 当前进度（2026-10-22）

F01 已通过本轮验收。课程要求的 C 最小集主干、综合任务链表实验及本轮口头检查已完成，可以进入 F02。该结论表示达到本阶段学习范围；独立编码、自查和稳定预测输出仍需在后续实践中巩固。验收记录见 [F01 C 最小集（三）](notes/F01-c-minimum-part3.md)，此前过程见 [第一部分](notes/F01-c-minimum-part1.md)和[第二部分](notes/F01-c-minimum-part2.md)。

- 知识范围：指针与二级指针、数组退化、字符串与字节缓冲区、struct/enum/typedef、宏与条件编译、函数指针与 void* 上下文、存储期与所有权、头文件/翻译单元/static/ABI。
- 综合产物：实现 `push_stack(TaskNode**, Operation, int)`（原计划名称为 push_task），登记指定回调并头插；实现 `run_tasks(TaskNode*, int, int)`，在 task.c 遍历执行 main.c 注册的回调，包括 main.c 内部链接的 static multiply_with_bias；创建、注册、执行与分层清理已接通。
- 设计约定：保留 TaskNode → Task → int context 的三块堆内存与 create_task；保留头插的 LIFO 顺序；单次注册失败保留原链表，调用者打印后可继续。按约定的任务链表验收，未将其描述为 FIFO 实现。当前 context 明确采用 int bias，run_tasks 借用链表与上下文，不移除节点或释放资源。
- 验证证据：严格 C11 构建和主程序运行通过；输入 bias 30/20/10、回调加/乘/加，实际遍历得到 bias 10/20/30、结果 16/28/36，两次销毁后 head 均为空。临时隔离驱动验证了空参数不分配、合法空表、登记不执行回调、头插，以及三处分配失败时原链表不变、本次失败产生的分配全部回收。此前单节点和三节点清理计数也通过。ASan/UBSan 此前因运行库缺失未执行，不能将分配计数等同于消毒器验证。
- 口头验收：解释指针副本与悬空别名、按值传参后复制到独立堆上下文、回调借用与销毁函数所有权、失败逐层回收且不影响原链表、static 函数通过地址跨模块调用、重复执行遍历不改变链表。别名置空与综合题漏算已纠正；综合题 28/16/35/18 为分析结果，与上述主程序实测结果分开记录。
- 后续巩固：声明、定义、调用保持一致；保存后核对实际编译文件；逐节点预测每次遍历；区分空指针检查与对象是否仍存活。
- 后续衔接：当日已进入 F02，并完成引用口头练习和首组生命周期/所有权代码实验；最新状态见下方 F02 当前进度。

## F02 当前进度（2026-11-02）

F02 已通过本阶段验收。RAII/移动语义、智能指针、基础模板、多态、lambda 与 C 风格回调桥接已完成对应课堂练习；
V8 包装类型和句柄生命周期核对通过；double-free 与 use-after-free 修复已通过 Valgrind，最终综合练习已严格编译运行通过。

笔记：[第一部分](notes/F02-cpp-minimum-part1.md)、[第二部分](notes/F02-cpp-minimum-part2.md)、
[第三部分](notes/F02-cpp-minimum-part3.md)、[第四部分](notes/F02-cpp-minimum-part4.md)。
实验入口见 [README](labs/00-foundations/cpp-minimum/README.md)。

- 保留成果：File 七组实验，包括 *target = std::move(*source) 的移动赋值；main.cc 的 shared_ptr、函数/类模板、抽象类多态及虚析构等实验。
- 本轮回调：无捕获 add 转函数指针，调用 2、4 得到 6；void* context 借用 int bias，先后得到 16、26。带捕获 work 在 bias=20 时创建，再通过无捕获 bridge 和 &work 调用，结果为 26。桥接代码在 test_context_callback 内，不是独立 test_lambda_bridge。
- 本轮 V8：使用 Node 24.20.0 的真实头文件完成 Maybe<int> 的 IsJust/FromMaybe/To；empty.To 失败后保留重置的 -99。test_maybe_local 使用默认空 Local<String>/MaybeLocal<String>，仅打印 ToLocal 失败返回值 0。
- 阅读范围：Local/MaybeLocal 的状态与转换；Maybe::To 和 MaybeLocal::ToLocal 的失败输出约定不同；HandleScope 管理局部句柄有效期，JS 对象由 V8 GC 管理；有效持久强句柄保活对象。没有初始化 V8 引擎、创建真实 JS 字符串或实测 GC。
- 内存故障历史：助手提供独立 memory_raii.cc 故障教材；默认浅拷贝导致同地址二次释放，Valgrind 3.26.0 已复现 Invalid free、ERROR SUMMARY 1、退出 99；释放后读取也已复现并保留修复前日志。没有泄漏不代表没有内存错误。
- 两项修复已验证：删除 Buffer 的复制构造/赋值，second 改为 Buffer& 借用；将 UAF 案例的 owner 声明放到函数外层，使 saved 最后一次读取先于 owner 析构。double-free、use-after-free 两个修复版均 ERROR SUMMARY 0、无泄漏、退出 0。当前源码已修复，错误示例作为历史材料保留。
- 本机证据：build/f02-cpp-minimum/valgrind-double-free-after-fix.log 与 valgrind-use-after-free-after-fix.log；UAF 输出 borrowed value: 42 后才出现 free 地址日志。
- 最终综合练习：test_owned_callback 已实现并接入 main。unique_ptr<Operation> p 管理 MultiplyOperation，保存 borrowed 后移动到 second，再通过 void* context 恢复 Operation* 并调用 run(2, 3)。实际输出依次为 1、6、MultiplyOperation destroy、Operation destroy；构建及运行退出码均为 0。完整输出记录于 build/f02-cpp-minimum/lifetime-owned-callback-check.log。
- V8 口头验收：学生正确回答 Nothing<int>::To 返回 false 且保留 out=-99；空 MaybeLocal::ToLocal 返回 false 并清空输出；普通 HandleScope 结束后其内部创建的 Local 失效，JS 对象不一定立即回收，跨作用域强引用可用 Global。此项是已有头文件实验、源码契约与口头理解核对。
- 续学入口：进入 F03 操作系统深入学习主线，从 OS00“程序如何进入内核，又如何回到用户态”开始，路线见 [OS_STUDY_PLAN.md](docs/OS_STUDY_PLAN.md)。
- 当前边界：F02 通过表示达到本阶段 C++ 最小集要求。V8 未初始化真实引擎或实测 GC；ASan/UBSan、独立自移动、分配失败注入仍未覆盖。后续通过真实运行时与 OS 实验继续巩固独立实现和诊断能力。
- 验收记录：2026-11-02 已完成最终构建运行和 V8 核对；本次文档整理沿用这些结果，未重新运行其他已通过实验。

## F03 / OS00 进展记录（2026-11-02）

笔记：[OS00（一）：系统调用边界与文件描述符生命周期](notes/OS00-syscalls-part1.md)。

- 已手写 add 与一次 write，严格构建、正常写入 13 字节及退出 0 已验证；无效 fd 变体得到 EBADF，perror 写入 fd 2，main 返回 -1 的外部退出状态为 255。源码已恢复正常 fd。
- 助手通过 GDB 验证普通调用、syscall 边界与实际 libc 指令：执行 syscall 前 rax=1、rdi=1、rdx=13，返回后 rax=13。参考上游 Linux v5.14 解释入口、分派和返回；未单步调试运行中的 Rocky 内核。
- 学生已复述 main → libc → syscall → 内核 → libc → main；理解寄存器名称与 ABI、strace 的用途，以及 exit 库函数和退出系统调用的区别。
- 学生报告已亲手完成重定向对照：fd 都为 1，目标由终端变成 stdout.txt。此项按学生观察记录，未将它记为助手独立复测。
- fd 生命周期练习已通过：file_write.c 使用 ssize_t 保存 write 结果，成功打开后的各条路径均关闭并检查；失败保持非零状态。最终严格构建、正常写入 11 字节/关闭/退出 0，以及 close 注入 EIO 后退出 1 已验证。
- 其他失败证据来自此前隔离运行：open 的 EISDIR 退出 255，write 的 ENOSPC 清理后退出 255，RLIMIT_FSIZE=5 下真实短写 11→5、文件为 hello、清理后退出 1。此后补充 close 错误检查及正常关闭失败的非零返回；最终版本对这些分支作代码核对，未重复全跑。
- 当时布置了[文件描述符的复用](labs/00-foundations/os-runtime/00-syscalls/FD_REUSE.md)，后续验证见下方。

## F03 阶段记录（2026-11-23）

- 已验证实验：fd_reuse 正常路径及两次 open 分别失败的路径。fd_offset 正常路径通过严格构建，dup 共享偏移得到 ABCX，独立 open 得到 XBC。此处沿用既有实测。
- 课堂推演：进程状态、上下文切换、fork 与 COW、exec 替换、waitpid 回收、PID 1 接管及信号；也做了死锁、资源分配图、优先级与周转时间的习题。
- 学生独立算出单核计算/I/O 调度题的差值 170 ms，并解释如何在批次总耗时与高优先级任务的完成时刻之间取舍。
- P/V 与 TLB 已预习。进程回收、mini-shell 和同步机制的独立实作尚待验收。下一课从线程共享边界进入竞态与同步。
- 详见 [F03 进程与调度笔记](notes/F03-process-scheduling.md)。

## F03 阶段记录（2026-12-02）

- 互斥锁计数、并发领取、条件变量等待和线程池关闭均已严格编译并运行验证。线程池常规与空队列关闭均退出 0。独立从空文件实现综合线程池仍待巩固。
- 虚拟内存已覆盖多级页表、TLB、缺页与权限、COW、mmap、VIRT/RES、置换、swap 和 OOM。复习题为 10/16，错题重测为 4/6。
- 文件系统已讲到目录项与 inode、硬链接与软链接、fd 生命周期、ext4 块组与位图、NTFS MFT、页缓存及日志提交与恢复。目前这些是理论与文档核对。
- 续学以理论为主，从 fsync 与文件名变更的持久化边界继续。实测与复习卡点见 [F03 线程同步、虚拟内存与文件系统](notes/F03-memory-and-filesystems.md)。

## F03 阶段记录（2026-12-03）

- 文件系统补充了文件与父目录的 fsync、同目录 rename 替换。虚拟内存补充了工作集超过可驻留空间时的抖动。
- OS06 已推演管道读写、EOF、EAGAIN、SIGPIPE 和 select/poll/epoll 的就绪通知。学生能说明 poll 唤醒后重扫，以及 epoll 回调记录就绪对象的作用。
- 共享内存单槽题中，学生独立判断覆盖后的两次读取都是 99，并用“取票、发票”解释 P/V。已讲跨进程 sem_init、sem_wait、sem_post。本节证据为口头推演和示例阅读。
- 见[管道、就绪通知与共享内存](notes/F03-ipc-and-event-io.md)。

## F03 阶段记录（2026-12-08）

- OS06 已完成本机 Unix 域 socket 与 `socketpair` 的口头推演，覆盖 `fork` 继承 fd 表、`shutdown(SHUT_WR)` 半关闭与 `close` 区别、`SOCK_STREAM` 字节流与 `SOCK_DGRAM` 报文截断、`socket/bind/listen/connect/accept` 的内核队列与独立 `conn_fd`、以及 `SCM_RIGHTS` 传 fd 概念。
- 推演检验中准确判断 `listen_fd` 未 `accept` 会在 LT 下重复就绪、`SOCK_STREAM` 合并读取与 `SOCK_DGRAM` 短缓冲截断、以及 `.sock` 文件大小为 `0`；同时纠正了三处关键边界：`conn_fd` 在对端 `SHUT_WR` 后仍持续触发 `EPOLLIN`（不移除或关闭会致 CPU 100% 空转）、`AF_UNIX` 强杀重启报 `EADDRINUSE` 源于目录项残留而非内存连接未释放、`epoll_ctl(DEL)` 不等于 `close` 以及延时回写与定时器（最小堆 + `epoll_wait` timeout / `timerfd`）的职责分离。
- 6 题自检盲测首轮 4/6（第 1、4、5 题准确通过，第 6 题选型正确但漏补共享内存同步搭档；卡点集中在第 2 题短 `buf` 连续读取流与数据报截断、第 3 题 `close(listen_fd)` 不影响已连接 `conn_fd` 及 `ECONNREFUSED`/`EMFILE`）。详见[管道、就绪通知与共享内存](notes/F03-ipc-and-event-io.md)。

## F03 阶段记录（2026-12-09）

- OS06 进阶完成口头推演与代码结构阅读：内核收发缓冲区量级与 `write()` 成功语义、短读/短写、阻塞 vs `O_NONBLOCK` 阻塞点、用户态发送队列 + 临时挂/摘 `EPOLLOUT` + 背压（Backpressure）、`epoll` LT vs ET、Node.js `Stream.pipe`（`EventEmitter` 语法糖 + 单块 64 KB 接力投线程池）与三种 `pipe` 辨析、`epoll` 拒收普通磁盘文件（`EPERM`）的口语与书面内核解释。
- 4 题盲测中第 1 题、2.1、第 3 题（LT/ET 与两条铁律）准确通过；纠偏了三处偏差：不做背压会导致用户态队列撑爆内存 OOM、全非阻塞 `epoll` 单线程唯一休眠点为 `epoll_wait()`、普通磁盘文件有 Page Cache 且阻塞源于未命中时的 DMA 读盘等待。随后学生独立复述了 DMA + 硬件中断标 `ready` + 调度唤醒链路，以及 `poll` 线程下半段重扫、`epoll` 等待队列属于 fd 自身而 `ep_poll_callback` 指向红黑树节点 `epitem` 的对象归属。
- 随后进一步推导并补齐 OS06 收尾：`epoll_wait` 直接运行在主线程的原因（有活不阻塞、无活借内核休眠）、`eventfd` 诞生的结构性原因（条件变量/信号量无法唤醒睡在 `epoll_wait` 中的线程，1 个 fd + 8 字节计数器且由写线程在 `eventfd_write` 中同步触发 `ep_poll_callback`），以及就绪模型（`epoll`）与完成模型（`io_uring` / Windows `IOCP`）的对照。详见[非阻塞 I/O、短读写、EPOLLOUT 背压与 epoll 深入](notes/F03-nonblock-epoll-backpressure.md)。

## F03 阶段记录（2026-12-10）

- 完成 `poll` 与 `epoll` 6 题专项闭卷自测（首轮 75~80 分；经追问补答与复盘后达 90~92 分）：深入拆清 `poll` 中断上下文与目标线程切回页表跑下半段的分工、改 PCB（`task_struct->state`）+ `schedule()` 的阻塞/唤醒本质、LT 下 `buf_len > 0 || 对端已关(EOF 永久状态位)` 的判定逻辑，以及多进程共享 `epoll` 导致跨进程 `fd = 7` 串号的根因；整理 10 条 OS06 随身闪记卡。
- 补充复盘 Linux 进程与线程的底层内核结构：Linux 无独立 TCB，所有可调度执行流统一为 `task_struct`（靠 `pid`/`tgid` 与 `clone()` 共享标志区分进程/线程），明确“无全局共享栈”、区分进程共享资产（`mm_struct`/`files_struct`/`signal_struct`）与线程私有上下文（寄存器/内核栈/用户栈），已补记至 [F03 进程与调度笔记](notes/F03-process-scheduling.md)。
- 当日正式推进 **OS07 网络路径（TCP）** 前两小步：完成 TCP 20 字节固定首部 + 0~40 字节动态选项的精确位宽拆解与独立默写、TCP 11 个状态分类、三次握手与服务端半连接/全连接双队列、四次挥手及 `CLOSE_WAIT`/`TIME_WAIT`。详见[TCP 首部、三次握手双队列与四次挥手](notes/F03-tcp-handshake-teardown.md)。

## F03 阶段记录（2026-12-11）

- 上午间隔复习高分通关：TCP 首部/三次握手/四次挥手复述 92 分（纠正 `FIN_WAIT_2`、`LAST_ACK` 与 `2 MSL` 非 `2 TTL`），`poll` 7 步复述满分（100 分），`epoll` 复述 93 分（拧清 LT 靠下半段重入就绪链表而非重触发回调、`O_NONBLOCK` 拼写），本机 IPC 复述 95 分。
- 完成 **OS07 后两小步** 并正式收官 OS07 核心理论：流量控制滑动窗口（`rwnd`）与拥塞控制（`cwnd`）分工、`min(rwnd, cwnd)`、`MSS=1460`（受以太网 `MTU=1500` 约束）vs `Window Scale` 并发在途窗口、端到端背压 5 步链条与持续计时器 1 字节零窗口探测（纯 ACK 不重传）、拥塞控制四阶段与 CUBIC/BBR、拔网线僵死连接与应用层心跳、`RST` 常见 4 种触发场景、协议分层厘清，以及 `ss -tanp` 实例对照（`LISTEN` 看全连接个数、`ESTAB` 看缓冲区字节数）。
- OS07 5 题闭卷自检首轮约 72 分：`rwnd`/`cwnd`、端到端背压 5 步链条、拥塞控制轻重丢包、拔网线心跳全拿满分；已纠偏 `MTU=1500` 决定 `MSS`、纯 ACK 不重传靠发送方探测包、海量 `CLOSE_WAIT` 系代码漏关与 `TIME_WAIT` 改长连接、以及 `ss -tanp` `Recv-Q` 含义与 `RST` 场景。详见[OS07 TCP 完整笔记](notes/F03-tcp-handshake-teardown.md)。
- 随后继续完成 **OS08（隔离、权限与限额）** 核心理论与 4 题闭卷复盘：拆透 `clone()` 统一模具与三组 `flags`、`namespace` 与 `nsproxy` 二级指针（解释 `init_nsproxy` 共享、K8s 同 Pod 共享 `struct net`、`PID` 多层编号数组、`docker exec` 与 `setns()`）、`docker run` 5 步真相与容器/VM 共享内核安全边界、`cgroups v2` 伪文件系统目录树与内存 OOM 137 / CPU Throttling / `pids.max` 三大内核拦截点，以及 Linux `rwx` / `capabilities`（含 `setcap`/`systemd`/`docker` 三种赋权示例）和 Node.js 容器两坑（`/proc/meminfo` 与 `os.availableParallelism()`）。4 题盲测中第 2、3、4.1 全部扎实通过，并补齐了容器共享内核逃逸面的安全边界。详见[隔离、权限与限额笔记](notes/F03-isolation-permissions-cgroups.md)。
- 截至当日，**OS00 ~ OS08（全部 9 个基础到生产核心单元）理论主干已圆满收官**。

## F03 阶段记录（2026-12-14）

- **OS09 起步准备（MIT `xv6-riscv`）**：克隆上游仓库至独立目录，固定 commit `fa2ddcb7ca87a77af579380a6eafd5aff163b44f`（实测 `kernel/` 45 文件 5,794 行，含 4 个 `.S` 汇编合计 251 行；`user/` 5,085 行；`mkfs/` 258 行），厘清 RISC-V 最小够用规矩（`sd`/`ld`/`sp`/`ra`/`a0~a7`/`ecall`/`ret` 与 `satp`/`sepc`/`scause`），确定 OS09 三层推进目标：xv6 四条主线（`pipe`/`proc`+`swtch`/`trap`+`syscall`/`kalloc`+`vm`）及环境就绪后动手做 `trace` + COW 改造、精读 Linux `fs/eventpoll.c` 与 `kernel/fork.c`、以及黑盒生产故障诊断。
- **OS00 ~ OS08 全 9 章地毯式间隔复习闭环**（均为口头推演与闭卷校验）：
  - **OS07 / OS08 复盘（90 分）**：持续计时器零窗口探测、`CLOSE_WAIT` 代码漏关、`LISTEN`/`ESTAB` `Recv-Q`、`RST`、`clone`/`nsproxy` 与容器共享内核全部通过；补牢 `MTU 1500 - IP 20 - TCP 20 = MSS 1460`（衔接以太网数据链路层 CSMA/CD 帧长上限）。
  - **OS03 虚拟内存深度翻新 + 闭卷复测（78 分 → 补齐两硬点闭环）**：以“4 层按需新建文件夹树（$512^4 \times 4\text{ KB}=256\text{ TB}$）”彻底打通多级页表物理落地（1~3 级存下级表物理页号，第 4 级叶子 PTE 存数据物理页首地址 + 权限位）、`8296` 实算走树 `/0/0/0/2 + 104`、4 KB 物理页批发 vs `malloc`/Slab 零售、`malloc`/`mmap` 5 步懒分配流水线、物理页空闲仓库 `freelist`/`struct page` 引用计数与动态搬家（Swap/COW/Compaction），并攻克 12-02 遗留的 `mmap` 偏移边界（`p[100]` 对应第 4197 字节、`p[5000]` 越界）和 Page Cache 已在内存仍需小缺页补表、硬件只认 `W=0` 只读位触发写保护缺页再由内核执行 COW 两处细节。
  - **OS00 / OS01 隔 21~42 天冷测（82 分）**：特权级切换 ≠ 线程切换、`dup` `ABCX` vs 独立 `open` `XBC`、`exec` 替换原因、`SIGTERM` vs `SIGKILL` 全部满分；纠偏普通缓冲 `write` 进 Page Cache 不触发 DMA 阻塞、`fork` 父拿子 PID 子拿 `0`、`exec` 后 PID 不变、僵尸进程耗尽 PID 池而非 fd。
  - **OS04 并发同步 + OS05 文件系统 WAL 隔 12 天冷测（58 分，已全量补牢）**：`rm` 目录项/硬链接/fd 引用计数、`tickets` 非逻辑原子原因、先 `P` 后 `lock` 防死锁全对；补齐互斥锁/CAS 修法、`pthread_cond_wait` 醒来自动重上锁与 `while` 防抢空/虚假唤醒、统一加锁顺序破死锁、优先级反转与优先级继承、`fsync` 文件与父目录、以及 WAL 写前日志 3 步提交重放机制。
- **OS09 源码首战破冰（MIT `xv6-riscv` commit `fa2ddcb7`）**：完整逐行读通 [kalloc.c](notes/OS09-xv6-kalloc-and-spinlock.md) 与 `spinlock.c`；顺手打通单/双缓冲 I/O 流水线资源互斥、稳态瓶颈与首尾排空边界。

## F03 阶段记录（2026-12-15）

- **上午 4 题回炉复测（60 / 100）**：昨日补牢的 `pthread_cond_wait` 睡前解锁/醒来重上锁、全局统一加锁顺序、WAL `COMMIT` 前后断电恢复全部满分焊牢；补齐遗忘项（`cond_wait` `while` 防抢空/虚假唤醒、优先级反转与继承、`kalloc` 空闲页前 8 字节存 `next` 与 `push_off` 防自死锁）。
- **`kalloc.c` 与 `spinlock.c` 深度补遗**：独立推导出头插法开机后从 `PHYSTOP` 末尾倒着往 `end` 分配；厘清 `(struct run *)pa` 视角转换与 `p += 4096` 步长契约、表头 `kmem` 在 `end` 前 `.bss` 而节点在 `end` 后空闲页、`PHYSTOP` 宏常量与裸机地址本质、以及 `push_off()` 靠 `csrrc` 关 `sstatus.SIE` 硬件电闸与内核态/用户态中断现场存放位置。详见 [OS09（一）笔记](notes/OS09-xv6-kalloc-and-spinlock.md)。
- **OS09 核心攻坚：`vm.c`（`walk` + `mappages`）全部打通并通过 92 / 100 闭卷验收**。详见 [OS09（二）笔记](notes/OS09-xv6-vm-walk-mappages.md)。

## F03 阶段记录（2026-12-16）

- **上午 3 题闪电热身复测：100 / 100 满分通关**：`PA2PTE`/`PTE2PA` 移位方向、`walk`/`mappages` 分工、`cond_wait while` 防抢空、`push_off` 防同锁中断压死内核栈底任务全部一字不差通过。
- **OS09 `xv6-riscv` 内存管理（`kalloc.c` + `vm.c`）正式 100% 毕业**（纯源码逐行拆解）。详见 [OS09（二）笔记](notes/OS09-xv6-vm-walk-mappages.md)。
- **OS09 攻克 `pipe.c` 全篇与 `proc.c` 阻塞唤醒防丢失机制**。详见 [OS09（三）笔记](notes/OS09-xv6-pipe-and-sleep.md)。

## F03 阶段记录（2026-12-17）

- **上午热身复盘（85 / 100）**：`do_free=0` 保护共享内核页、`sleep`/`wakeup` `p->lock` 关中断 + 复查 `chan` 均满分通过；补齐 `w_satp` 合闸机制与 3 级（512 GB）vs 4 级（256 TB）页表上限区分。
- **个人 `xv6-riscv` Fork 建仓与独立读码深挖**：
  - 将本地 `xv6-riscv` 关联至个人 fork [kiliaosi/xv6-riscv](https://github.com/kiliaosi/xv6-riscv)（`origin`，`mit-pdos/xv6-riscv` 保留为 `upstream`），同步提交了在 `kalloc.c`、`pipe.c`、`vm.c`、`riscv.h` 中亲手写下的阅读注释，并更新 `node-runtime-lab` 全仓 OS09 链接。
  - **独立通读源码反问深挖**：厘清 `etext` vs `end` 分工、`MAKE_SATP`/`csrw satp` 掐断直通电路、`user/user.ld` `. = 0x0` 实锤链接器排虚拟地址与“地址虚实取决于 `satp` 视角”、56 位物理地址与 64 位 Sv39 PTE（`10+44+10`）、`0xC0A07009` `PX` 两刀裁剪与恒定 12 位页内偏移、`pipe` 双 fd 触发 EOF vs 单 fd “桶”与 Linux `eventfd`、`&pi->nread` 天然唯一地址暗号，并自主推导出真实 Linux `epoll` 注册/触发回调需用 `spin_lock_irqsave` 护队列。
- **OS09 第 3 站起步（`proc.h`）**：拆通 `struct cpu`、`struct proc`（PCB）全字段，区分 `p->trapframe`（31 寄存器跨态快照）与 `p->context`（14 寄存器内核态 `swtch` 快照），完整读通 `wakeup()` 19 行源码。

## F03 当前进度（2026-12-18）

- **独立完整通读 `kernel/vm.c` 全 521 行并深挖架构边界**（纯静态源码阅读与因果推演，无实机编译/GDB 验证）：
  - 吃透 `typedef uint64 *pagetable_t` 指针步长切片与 4096 字节 / `& 0x1FF` 双契约；
  - 独立质疑 `uvmdealloc()` 仅从尾端缩容的局限，结合 `PGROUNDUP` 半页保护、`uvmalloc` 回滚、`user/umalloc.c` 与真实 Linux `brk` 堆顶碎片痛点，串联到 `mmap`/`munmap` 与 `madvise(MADV_DONTNEED)` 演进动机；
  - 自主复盘 `uvmunmap`（`do_free` 清理叶子并置 `0`）与 `freewalk`（自顶向下递归钻入、自底向上后序拆空目录页）；
  - 拆通 `uvmclear()`（`clear` 指清零 `PTE_U` 位）与 `exec.c` 栈底 Guard Page 护卫页，厘清主流 CPU 硬件无栈底边界寄存器、靠 MMU 页表权限零开销硬件拦截栈溢出的本质；
  - 厘清 `copyout`/`copyin`/`copyinstr` 内核视角命名（对照 Linux `copy_to_user`/`copy_from_user`）及跨页表手动 `walkaddr()` 搬运原因；
  - 打通 `vmfault()` 给 `sys_sbrk` 懒分配单页补票的分工，以及 `ismapped()` 对 `PTE_V=1` 的 Guard Page 拒绝补票并触发 `usertrap()` 强杀的完整闭环。详见 [OS09（二）笔记](notes/OS09-xv6-vm-walk-mappages.md)。
- **当前能力冷静校准**：已越过纯 C 教学级内存源码静态阅读门槛并具备底层因果推理能力；当前明确短板在于尚未打通动态控制流（调度切换与中断/系统调用）及尚未上 QEMU/GDB 动手改码排错。
- **下一步（周末重点推进）**：正式解剖 **OS09 第 3 站（`swtch.S` + `scheduler()` / `sched()` / `yield()` / `fork()` / `exit()` / `wait()`）** 与 **第 4 站（`trampoline.S` + `trap.c` + `syscall.c`）**，合龙整个 `xv6-riscv` 控制流闭环。

## 训练日志

| 日期 | 模块 | 产物 | 卡点 | 下一步 |
| --- | --- | --- | --- | --- |
| 2026-09-09 | 初始化 | 课程骨架、环境脚本、官方资料索引；Rocky 基础工具链通过，libuv 1.52.1 两组官方测试通过 | 完整诊断工具组按阶段安装 | F00 学习与口头验收 |
| 2026-09-09 | 双环境改造 | 增加原生 Windows 11 激活、检查、源码拉取脚本及平台运行矩阵 | Windows 工具链待回家后验收 | 在任一机器开始 F00 |
| 2026-09-10 | F00 进行中 | 完成编译流水线以及 readelf、GDB、strace、perf 基础观测 | Section/Segment 保留工作级认识，后续按需回查 | F00-4 CMake/Make 增量构建，然后完成本节验收 |
| 2026-09-14 | F00 → L01 | 完成 CMake/Make 增量构建认识；增加跨平台 libuv loop 实验骨架 | 不手写 CMake，按需阅读现有配置 | 构建并预测第一个 timer/loop 程序 |
| 2026-09-14 | L01 进行中 | 手写空 loop 与一次性 timer；验证 active 状态、异步关闭、回调线程、poll 超时及 Node Timer 边界 | active、closing、referenced 仍需分开实验 | 观察 closing/ref 状态与三种 uv_run 模式 |
| 2026-09-15 | F01 进行中 | 手写一级/二级指针、结构体布局、自引用结构体、栈上链表和单个堆节点；严格构建通过 | 对齐规则修正为“按下一个成员要求放置、末尾按整体对齐补齐”；`void *` 使用前须恢复具体类型 | 实现 `create_node` 与动态链表，继续数组/字符串/缓冲区和函数指针 |
| 2026-10-21 | F01 进行中 | 补齐动态链表、缓冲区、回调/context、多文件 Task 模块、头插任务链表与 TaskStatus；严格重建和相关内存计数检查通过；完成 static 与 ABI 口头检查 | 明确释放对象不等于清空指针、局部 current 不等于调用者 head；接受头插与单项失败跳过的设计选择；独立自查仍需巩固 | 实现 push_task 注册可选择的回调，保留头插和失败跳过策略，再进行综合验收 |
| 2026-10-22 | F01 通过验收 | 完成 push_stack、Operation 数组、static 乘法回调及 run_tasks；严格重建与混合回调运行通过；注册失败路径和口头综合检查通过；补齐第三部分笔记 | 纠正悬空别名及综合题漏算；声明/定义/调用一致性和独立自查仍需巩固 | 进入 F02，从值复制与引用开始，再学习生命周期与 RAII |
| 2026-10-22 | F02 进行中 | 完成引用口头练习及 Trace、作用域/提前 return 清理、unique_ptr 移动和函数接管所有权四组实验；C++20 严格重建与输出核对通过；新增第一部分笔记 | 纠正默认空智能指针、声明顺序及调用/日志漏写；区分智能指针变量、动态对象与所有权 | 手写管理真实 C 资源的 RAII 类，明确复制约束与失败清理 |
| 2026-10-27 | F02 进行中 | 完成六组 File RAII 实验、借用、移动构造及按值参数接管；严格构建、五个文件字节和资源关闭顺序通过核对；新增第二部分笔记和可见终端任务 | 巩固对象/引用/智能指针的成员访问、显式返回值、保存后的实际源文件；右值引用和赋值运算符重载已讲解 | 实现并验证 File 移动赋值，随后继续 shared_ptr 等 F02 剩余内容 |
| 2026-10-29 | F02 进行中 | 完成 File 移动赋值、shared_ptr、函数/类模板、抽象类多态与虚析构、lambda 值/引用捕获；新增第三部分笔记 | 区分移动指针与移动对象、const 成员函数、纯虚接口及捕获时机；下班提交按用户要求不重新运行验证 | 无捕获 lambda 转函数指针，随后 C 回调/context 桥接 |
| 2026-10-30 | F02 进行中 | 完成 lambda 函数指针/context/闭包对象桥接；V8 Maybe 与空句柄实验；用 Valgrind 复现默认浅拷贝导致的 double-free | 区分 Maybe/MaybeLocal 输出约定、句柄与 GC 对象生命周期，以及无泄漏与无内存错误 | 先修 double-free，再复现并修复 use-after-free，随后综合验收 |
| 2026-10-30 | F02 资源错误修复 | 禁止 Buffer 复制并改为引用借用；UAF 的 owner 外移，保证最后一次读取早于析构；两条修复路径 Valgrind 均 0 错误、无泄漏、退出 0，保留修复前日志 | 非空借用指针仍可能悬空；引用不是新增资源所有者；无泄漏与无非法访问是不同检查 | 基于已有代码完成 F02 短综合验收，暂不标整阶段通过 |
| 2026-10-30 | F02 下班保存点 | 保存 test_owned_callback 空函数和综合练习要求，函数体、前置声明、main 调用尚待补齐；此次未编译或运行新练习 | 借用指针应在新所有者 second 存活期间使用；预期输出尚非实测结果 | 回家补全综合练习并验证，再核对 V8 失败处理与句柄生命周期，完成 F02 后进入 F03 |
| 2026-10-30 | F03 目标升级 | 将操作系统从最小集调整为深入学习主线，新增路线与分层验收，更新总纲和平台安排 | 当前只调整计划，F03 尚未开始；保持 F02 收尾任务 | 完成 test_owned_callback 与 V8 短核对后，从 OS00 进入执行与内核边界 |
| 2026-11-02 | F02 通过验收 | 完成 test_owned_callback，严格构建与运行退出 0，实际输出 1/6/派生析构/基类析构；V8 最后三项核对全部正确 | 纠正 void* 上下文实际类型不匹配和遗漏返回值输出；巩固移动所有权后借用指针有效期及句柄与 GC 的区别 | 进入 F03 深入 OS，从 OS00 的用户态/内核态与系统调用开始 |
| 2026-11-02 | F03 / OS00 开始 | 布置普通函数调用与系统调用的对照实验，准备 Linux C 脚手架、独立构建入口与可见 strace 任务 | 用户态/内核态权限切换与线程调度分别理解；实验尚未实现或验收 | 学生实现 add 与一次 write，检查返回值，然后观察系统调用记录 |
| 2026-11-02 | F03 / OS00 下班保存点 | 完成 add/write 与 open→write→close 两个 C 实验；观察 syscall 指令、寄存器和标准输出重定向；补充 OS00 第一部分笔记及 fd 复用脚手架 | 纠正 errno/退出状态混淆、失败路径漏 close、清理成功覆盖业务失败及正常 close 失败仍退出 0；最终正常/模拟关闭失败通过，其他失败与真实短写沿用此前证据 | 完成 fd_reuse.c，打印 first/saved/second 并用 strace -y 观察编号复用；OS00 整体继续进行 |
| 2026-11-23 | F03 进程与调度 | 补录 fd 复用与偏移实测结果；整理进程生命周期、信号、死锁和调度笔记 | 独立算出 CPU/I/O 调度题差值 170 ms，解释总耗时与高优先级任务完成时刻的取舍 | 线程共享边界、竞态与同步 |
| 2026-12-02 | F03 线程、内存与文件系统 | 补录线程同步实验、虚拟内存理论、文件系统日志与恢复笔记 | 首轮 10/16，重测 4/6。页表映射与内存驻留、mmap 起始偏移与长度仍需巩固 | 以理论为主，从 fsync 与文件名变更的持久化边界继续 |
| 2026-12-03 | F03 进程间通信与事件 I/O | 推演管道、poll/epoll 和共享任务槽，补充文件持久化与内存抖动笔记 | 唤醒到调度之间的时序、就绪信息与数据读取、共享槽覆盖与归还空位 | Unix 域 socket 与 socketpair |
| 2026-12-08 | F03 本机 socket 与 epoll | 推演 socketpair、shutdown 半关闭、SOCK_STREAM/SOCK_DGRAM、命名 Unix socket 建连与 accept 独立 conn_fd、epoll LT 的 EOF 处理及定时分工，补录笔记与 6 题自检对比 | 盲测 4/6；已纠正 LT EOF 空转、AF_UNIX 残留路径项与 epoll 退订边界，短 buf 连续读写/截断与 close(listen_fd) 独立生命周期、ECONNREFUSED/EMFILE 仍需结合实验固化 | OS06 边缘触发 ET、短读写与 EPOLLOUT 背压 |
| 2026-12-09 | F03 OS06 理论收尾 | 推演内核缓冲、短读写、O_NONBLOCK、EPOLLOUT 与背压、LT/ET、Node Stream.pipe 与三种 pipe、epoll 拒收普通文件及 DMA 链路、poll/epoll 对象归属、eventfd 跨线程唤醒与就绪/完成模型对照；阅读非阻塞 epoll C 示例并完成 4 题盲测对比 | 纠正无背压致 OOM、全非阻塞唯一休眠点为 epoll_wait、普通文件有 Page Cache 与 EPERM 原因；巩固 O_NONBLOCK 命名、fd 等待队列归属及 eventfd 同步唤醒链路 | 进入 OS07 网络路径（TCP） |
| 2026-12-10 | F03 巩固复习 + OS07 TCP（一） | 完成 poll/epoll 6 题专项闭卷自测（补答后 90~92 分）与 Linux 进程/线程内核结构补录；推进 OS07 前两小步：TCP 首部 5 行默写通过、三次握手双队列、四次挥手与 CLOSE_WAIT/TIME_WAIT | 拆清 poll 中断与目标线程下半段（PCB+schedule）、LT EOF 状态位、多进程先 fork 再建 epoll、无全局共享栈；纠正 TCP 第 3 次握手为 SYN=0/ACK=1、PSH 与 URG 区别、仅主动关闭方进 TIME_WAIT | OS07 第 ③ 小步（滑动窗口流量控制与拥塞控制） |
| 2026-12-11 | F03 间隔复习 + OS07 & OS08 理论收官 | 上午间隔复习 TCP/poll/epoll/IPC 均 92~100 分通关；完成 OS07 后两小步及 5 题闭卷（72 分）；接着完成 OS08（clone、namespace/nsproxy/setns、cgroups v2、capabilities、容器两坑）及 4 题复盘；OS00~OS08 核心理论全部闭合 | OS07 纠偏 MTU=1500/纯 ACK 不重传/海量 CLOSE_WAIT 与 TIME_WAIT/ss Recv-Q/RST；OS08 拆清 clone 三组开关、nsproxy 二级指针与容器共享内核安全边界 | 开启 L 阶段（libuv）或本地 Linux 完整真实应用实战 |
| 2026-12-14 | F03 全章间隔复习 + OS03 虚拟内存翻新 + OS09 首战破冰 | 完成 OS07/08（90 分）、OS00/01（82 分）、OS04/05（58 分）全 9 章闭卷扫盲；彻底翻新 OS03 虚拟内存（复测 78 分）；克隆固定版 `xv6-riscv`（`fa2ddcb7`），完整读通 `kalloc.c` 与 `spinlock.c` 并补单/双缓冲流水线辨析；新增 OS09 第一篇笔记 | 攻克 mmap 边界与多级页表叶子映射；拆透 `kernel.ld` `end` 锚点、零开销空闲链表、硬件原子指令与 `push_off` 关本核中断防自死锁；补牢 Page Cache 小缺页、COW `W=0`、fork/僵尸、cond_wait `while`、统一锁序/优先级继承与 WAL 3 步重放 | 2 分钟复测今日 3 处补牢点，继续解剖 `xv6-riscv` `pipe.c` 与 `vm.c` `walk()` |
| 2026-12-15 | OS09 `xv6-riscv` 内存管理攻坚（`kalloc`/`spinlock` 补遗 + `vm.c` `walk`/`mappages`） | 上午 4 题回炉复测（60 分，焊牢 `cond_wait` 解/加锁、锁序与 WAL）；补遗 `kalloc` 倒序分配/`(struct run *)pa`/`PHYSTOP`/`csrrc` 关中断与中断栈存放；彻底啃通 `vm.c` `walk()` 与 `mappages()` 并通过闭卷验收（92 分），新增 OS09 第二篇笔记 | 攻克 `PX`/`PA2PTE`/`PTE2PA`、10 位 PTE 开关、非叶子 vs 叶子身份区分与 `walk` 返回格子指针分工；纠偏 `>>`/`<<` 移位符号方向；厘清内核 `panic` Fail-Fast 边界 | 扫尾 `vm.c` `uvmcopy()`（为 COW 铺路），转入 `pipe.c` 或 `proc.c` + `swtch.S` |
| 2026-12-16 | OS09 `vm.c` 毕业 + `pipe.c` & `sleep`/`wakeup` 并发深挖 | 上午 3 题闪电复测 **100 分满分**；读通 `uvmcopy`（推导 COW 三要素）、`uvmunmap`/`freewalk`/`kvmmake`/`kvminithart` 完成整个 `xv6` 内存管理毕业；读通 `pipe.c` 全篇与 `proc.c` `sleep_prepare`/`sleep`/`wakeup` 防丢失唤醒，新增 OS09 第三篇笔记 | 拆清 `etext` 权限分段、`w_satp` 启分页后内核自身访存亦须查页表、`do_free=0/1` 保护 `TRAMPOLINE`；复习二级指针；独立抓出 `sleep` 检查后竞态漏洞并用 `p->lock` 印证，对比 `xv6` 扫 64 格与 Linux `wait_queue` | 进入 OS09 第 3 站：`proc.h` + `swtch.S`（38 行切换）+ `proc.c` `fork`/`scheduler` |
| 2026-12-17 | OS09 `proc.h` 起步 + `xv6` 个人 Fork 注释同步与底层细节反刍 | 上午热身 85 分；关联并推送个人 fork `kiliaosi/xv6-riscv`（提交 `kalloc.c`/`pipe.c`/`vm.c`/`riscv.h` 注释）并同步 `node-runtime-lab` 链接；拆通 `proc.h` PCB 与 `trapframe`/`context` 双快照，反刍 `user.ld` `. = 0x0`、`satp`、56 位物理地址、`PX` 两刀裁剪、单/双 fd 管道与 Linux `epoll` `spin_lock_irqsave` 推导 | 纠正 3 级（512 GB）vs 4 级（256 TB）上限；彻底吃透 `0x1FF` 9 位遮光板、恒定 12 位页内偏移与地址虚实视角本质 | 解剖 `swtch.S`（40 行）+ `scheduler()` / `sched()` / `fork()` 上下文切换 |
| 2026-12-18 | OS09 `vm.c` 全 521 行通读与架构边界收口 | 独立通读完 `kernel/vm.c` 全篇，补录 `pagetable_t` 指针切片、`uvmdealloc` 尾端缩容与 `mmap` 演进、`uvmclear` 与 CPU 栈底 Guard Page 硬件拦截、`copyout`/`copyin`/`copyinstr` 内核视角与 `vmfault`/`ismapped` 懒分配补票闭环至 OS09（二）笔记，完成阶段能力冷静校准 | 明确当前仍属静态源码阅读阶段，尚缺动态控制流（调度与中断）与 QEMU/GDB 实机改码验证 | 周末集中推进 OS09 第 3 站（`swtch.S` + `scheduler`/`fork`）与第 4 站（`trampoline.S` + `trap.c`/`syscall.c`） |
