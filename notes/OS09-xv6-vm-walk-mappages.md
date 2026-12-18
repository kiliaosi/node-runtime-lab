# OS09（二）：`xv6-riscv` 3 级页表源码（`vm.c`：`walk` 与 `mappages`）

整理日期：2026-12-15。  
状态：纯源码逐行拆解、交互图推演与闭卷自检（**92 / 100**）；尚未在 Linux/QEMU 中编译或 GDB 实测。

- **源码学习仓库**：[xv6-riscv（个人 Fork）](https://github.com/kiliaosi/xv6-riscv)（fork 自官方 [MIT xv6-riscv](https://github.com/mit-pdos/xv6-riscv)，上游基线 commit `fa2ddcb7ca87a77af579380a6eafd5aff163b44f`，覆盖 `kernel/vm.c` 与 `kernel/riscv.h`）。

## 1. 内核位运算 4 板斧与移位方向口诀

整个 `xv6` 与 Linux 内核中 99% 的位运算可归结为 4 种基本操作（读源码时把底层宏当黑盒工具即可，不必每次手算）：

| 目的 | 写法 | `xv6` 实例 |
| --- | --- | --- |
| 查开关是否开启 | `x & FLAG` | `*pte & PTE_V` |
| 开启开关（置 `1`） | `x \| FLAG` | `PA2PTE(pa) \| perm \| PTE_V` |
| 关闭开关（清 `0`） | `x & ~FLAG` | `*pte &= ~PTE_W`（COW 设只读） |
| 切出中间一段位 | `(x >> 右移位) & 掩码` | `PX(level, va)` |

- **移位方向口诀（“右边是悬崖”）**：
  - **右移 `>>`**：箭头指右，把整串数字往右推 → **右边低位掉下悬崖被丢弃**；
  - **左移 `<<`**：箭头指左，把整串数字往左推 → **右边腾出空位自动补 `0`**。

## 2. `PX(level, va)`：从高位往低位按层切虚拟地址

RISC-V Sv39 为 **3 级页表**（自顶向下编号为 `level = 2 → 1 → 0`，低 12 位为页内偏移）：

```text
位号：  38..30 (9位)   29..21 (9位)   20..12 (9位)    11..0 (12位页内偏移)
归属：  第 2 层下标     第 1 层下标     第 0 层下标     页内偏移 (0~4095)
跨度：  1 格管 1 GB     1 格管 2 MB     1 格管 4 KB     页内具体字节
```

- **宏展开（`riscv.h`）**：
  ```c
  #define PXMASK         0x1FF                  // 二进制 1 1111 1111（9 个 1 = 511）
  #define PXSHIFT(level) (12 + (9 * (level)))
  #define PX(level, va)  ((((uint64)(va)) >> PXSHIFT(level)) & PXMASK)
  ```
- **为何不能省略 `& 0x1FF`**：`>>` 只砍掉了右边的低位，`level = 1` 与 `level = 0` 的左边仍粘着更高层的下标；必须用 `& 0x1FF`（等价 `% 512`）砍掉左边高位，两刀夹出 `0 ~ 511` 的合法数组下标，否则访问 512 格页表必然越界。
- **边界实算验证**：
  - `va = 0x000000001`：唯一的 `1` 在第 `0` 位（页内偏移），`PX(2)` 取位 `30~38` 返回 `0`，路径 `/0/0/0` + 偏移 `1`（直到 `va >= 0x40000000` 即 `1 GB`，`PX(2)` 才首次变为 `1`）；
  - `va = 8296 (0x2068)`：`PX(2)=0`、`PX(1)=0`、`PX(0)=2`，偏移 `104`。

## 3. RISC-V PTE 格式：`PA2PTE`、`PTE2PA` 与 10 位开关

先分清三个缩写：**`VA`（虚拟地址）**、**`PA`（物理地址）**、**`PTE`（页表格子的 8 字节硬件格式，绝不是虚拟地址）**。

- **为何需要格式转换**：4 KB 对齐的物理地址 `PA` 尾巴留了 **12 位 `0`**；RISC-V 硬件规定 `PTE` 尾巴只留 **10 位放开关灯**，物理页号必须紧挨第 10 位往左存放。
  - `PA2PTE(pa) = (pa >> 12) << 10`：右移 12 位丢掉右侧 12 个 `0` → 左移 10 位在右侧空出 10 个 `0` 给控制位；
  - `PTE2PA(pte) = (pte >> 10) << 12`：右移 10 位甩干净右侧 10 位控制灯 → 左移 12 位补回 12 个 `0` 还原真实物理地址（不能直接写 `<< 2`，否则低位 `PTE_V=1` 未清零会导致地址偏移出错）。
- **真实 `xv6` 物理地址实测**：
  - `pa = 0x80026000` → `PA2PTE(pa) | PTE_V` = `0x20009800 | 0x1` = `0x20009801`（叶子带 `R|W|U|V` 即 `0x17` 时为 `0x20009817`）；
  - `PTE2PA(0x20009801)` 与 `PTE2PA(0x20009817)` 右移 10 位均得 `0x80026`，左移 12 位均精确还原回 `0x80026000`。
- **低 10 位开关图谱（位 `9..0`）**：
  ```text
  位号：   9   8    7   6   5    4   3   2   1   0
  名称：  [ RSW ]   D   A   G    U   X   W   R   V
          └软件自用┘ └─硬件统计─┘  └── 核心 5 盏门禁灯 ──┘
  ```
  - `PTE_V`（位 0）：总电源有效开关；`V=0` 时硬件无视其余 63 位直接报缺页。
  - `PTE_R / W / X / U`（位 1~4）：读/写/执行/用户态门禁。
  - `G / A / D`（位 5~7）：全局页、访问位（LRU 依据）、脏位（区分干净/脏页）。
  - `RSW`（位 8~9）：芯片留给操作系统自定义的 2 位软件标记（后续写 COW 实验可借位 8 定义 `PTE_COW`）。

### 非叶子（中继）节点 vs 叶子节点

- 整张中继表占 1 块 `4 KB` 物理页（512 格 × 8 B）。
- **非叶子节点（L2 / L1）**：`PTE2PA(*pte)` 指向**下一级页表（4 KB 目录页）的首地址**；低 10 位仅 **`V = 1`**，**`R / W / X` 全为 `0`**（RISC-V 硬件据此判断继续往下跳）。
- **叶子节点（L0）**：`PTE2PA(*pte)` 指向**真正存数据的 4 KB 物理页首地址**；**`V = 1` 且 `R / W / X` 至少有一位为 `1`**。

## 4. `walk()` 与 `mappages()` 职责分工

### 4.1 `walk(pagetable_t pagetable, uint64 va, int alloc)`（`vm.c:98-116`）

- **定位**：3 级页表导航员（`alloc = 1` 时带按需修路功能），**只负责回填前两级（L2 / L1）中继格子**，最后返回第 0 层叶子格子的指针。
- **循环为何只跑 `level = 2` 和 `level = 1`**：`level=2` 查根表拿到 L1 表，`level=1` 查 L1 表拿到 L0 表；两圈结束后 `pagetable` 已指向最底层 L0 叶子表。
- **关键细节**：
  - `else` 分支 `if (!alloc || (pagetable = (pde_t *)kalloc()) == 0)` 在条件括号里顺手完成了新子表分配与 `pagetable` 游标切换，而 `pte` 仍钉在父表空格子上；
  - 新页必须立刻 `memset(pagetable, 0, PGSIZE)` 清零，防止 `kalloc()` 刷的垃圾值 `5`（最低位为 `1`）被硬件误判为 512 格全有效；
  - `*pte = PA2PTE(pagetable) | PTE_V;` 将父表空格子与刚建好的新子表正式牵上线；
  - 返回值 `return &pagetable[PX(0, va)];` 返回的是**指向 L0 叶子 8 字节格子本身的指针 `pte_t *`**（三层区分：`pte` 格子地址 → `*pte` 格子内 8 字节值 → `PTE2PA(*pte)` 真正数据物理页首地址），以便调用方直接修改格子内容（建映射、取消映射清零、或 COW 改权限）。

### 4.2 `mappages(pagetable, va, size, pa, perm)`（`vm.c:147-175`）

- **职责**：专门负责往第 3 级（最底层 L0 空叶子）填写真实数据页映射。
- **为何既调 `walk()` 又由参数传入 `pa`**：`mappages` 是新建登记而非查询，`walk()` 交出的 L0 叶子格子此时全为 `0`（若 `*pte & PTE_V` 为真反而会 `panic("mappages: remap")`），故必须由外部传入目标 `pa`，执行 `*pte = PA2PTE(pa) | perm | PTE_V;` 落盘。
- **为何 `a += PGSIZE` 与 `pa += PGSIZE` 同步推进**：支持一次性将连续多页虚拟区间 `[va, va+size)` 逐页映射到连续多页物理区间 `[pa, pa+size)`；单页映射在首轮 `a == last` 即 `break`。

## 5. 延伸对照：Linux 页表与内核 `panic` 边界

- **对照真实 Linux**：Linux 为兼容多架构与 4/5 级页表，将 `walk()` 展开为 `pgd_offset → p4d_alloc → pud_alloc → pmd_alloc → pte_alloc_map`，纯主干思想与 `xv6` 18 行 `walk()` 完全一致；多出的数千行主要处理 HugePage、细粒度多核锁、内存紧张回收与多架构宏折叠。
- **内核 `panic` 的严格边界**：
  - **正常资源耗尽 / 用户错误**（如 `kalloc()` 耗尽返 `0`、非法 fd、用户空指针）：绝不 `panic`，返回错误码或仅用 `SIGSEGV` 杀掉单个用户进程；
  - **内核自身不变量破损**（如 `kfree` 释放内核代码区、本核重复抢同一自旋锁、`mappages` 覆写已有映射）：必须 Fail-Fast 立刻 `panic` 止损，避免带着损坏的内核状态静默污染磁盘和跨进程数据（Linux 生产环境另设中间态 Oops 尽量保住整机）。

## 6. 闭卷巩固自检实录（2026-12-15，92 / 100）

1. **循环次数与返回值（满分）**：准确答出 `level=2` 取 L1 页、`level=1` 取 L0 页故循环到 `1` 即可；`return &pagetable[PX(0, va)]` 返回 L0 叶子 8 字节格子的指针，便于外部访问和修改值。
2. **`PA2PTE` 与 `PTE2PA` 细节（逻辑满分，已纠偏符号方向）**：每步丢弃位宽与补位逻辑全对，口误将 `>>` 与 `<<` 写反；已按“右边是悬崖：先 `>>` 推下悬崖丢尾巴，再 `<<` 往左腾位补 `0`”纠偏焊牢。
3. **非叶子 vs 叶子节点区分（满分）**：准确答出非叶子转 PA 指下一级页表首地址、`V=1` 且权限全 `0`；叶子转 PA 指真实数据页首地址、`V=1` 且权限位至少有 1 位为 `1`。

## 7. `vm.c` 下半场收官（2026-12-16）：`uvmcopy`、`uvmunmap`/`freewalk` 与开机 `kvminithart`

> 2026-12-16 上午 3 题闪电复测（`PA2PTE`/`PTE2PA` 移位方向、`walk`/`mappages` 分工、`cond_wait while` 与 `push_off` 栈底死锁）**100 / 100 满分通关**，随后完成 `vm.c` 剩余全部核心逻辑阅读，`xv6` 内存管理模块正式收官。

### 7.1 `uvmcopy()`（`vm.c:328-355`）与 MIT COW Fork 改造蓝图

- 原版 `xv6` 故意未实现 COW，`uvmcopy(old, new, sz)` 逐页执行：`walk(old, i, 0)` → `PTE2PA` → `kalloc()` → `memmove(mem, pa, PGSIZE)` 全量拷贝 → `mappages(new, i, PGSIZE, mem, flags)`；中途内存耗尽则 `goto err` 调用 `uvmunmap` 全量回滚。
- **后续动手改造 COW 的三要素**：
  1. 删去 `kalloc()` 与 `memmove()`，直接将子进程映射到父进程原物理页 `pa`；
  2. 对可写页将父子双方的 `PTE_W` 清 `0`（改只读骗硬件拦截写操作），同时借 RISC-V 留白位第 8 位（`RSW`）置 `PTE_COW = 1`；
  3. 在 `kalloc.c` 为每块物理页新增引用计数 `refcnt[]`，共享时 `+1`，`kfree()` 时 `-1` 直至归零才真正归还 `freelist`。

### 7.2 销毁回收分层：`uvmunmap` + `freewalk` + `uvmfree`

- **`uvmunmap(pagetable, va, npages, do_free)`（`vm.c:223-243`）**：
  - 使用 `walk(pagetable, a, 0)`（只查不建，避免拆表时误分配），遇到空目录或 `V=0` 直接 `continue`；
  - `do_free = 1` 时先 `kfree(PTE2PA(*pte))` 归还底层 4 KB 物理页，`do_free = 0` 时不碰物理页；
  - 无论 `do_free` 为何值，均执行 `*pte = 0` 擦除 L0 页表格子解绑。
- **`freewalk(pagetable)`（`vm.c:295-310`）**：后序递归扫描 512 格，识别非叶子中继目录（`(pte & PTE_V) && (pte & (PTE_R | PTE_W | PTE_X)) == 0`）先递归拆子表，若发现残留有效叶子则 `panic("freewalk: leaf")`，最后在循环结束后才 `kfree(pagetable)` 归还自身（避免提前 `kfree` 触发 `memset(..., 1, 4096)` 抹掉子表地址）。
- **为何拆成 `uvmunmap` + `freewalk` 两步（架构精髓，见 `proc.c:210-215` `proc_freepagetable`）**：
  1. 并非所有叶子物理页都归进程独占——如 `TRAMPOLINE` 是全机共享的内核代码页，必须先用 `uvmunmap(..., do_free = 0)` 仅解绑不释放，私有用户页才在 `uvmfree` 里 `do_free = 1`；
  2. 顺带白赚一道防内存泄漏安检门：凡漏清理的叶子都会被 `freewalk` 当场 `panic` 揪出。

### 7.3 开机 1:1 内核映射与硬件启分页：`kvmmake` + `kvminithart`

- **`etext` 与分段门禁（`vm.c:21-53` & `kernel.ld:20`）**：`etext` 为内核代码段结尾锚点。`kvmmake()` 通过 `kvmmap`（封装 `mappages`）按 1:1 恒等映射铺设内核页表：
  - `[KERNBASE, etext)` 长度 `etext - KERNBASE`，权限 **`PTE_R | PTE_X`**（只读 + 可执行，防内核写 bug 破坏自身指令）；
  - `[etext, PHYSTOP)` 长度 `PHYSTOP - etext`，权限 **`PTE_R | PTE_W`**（可读 + 可写，不可执行）；
  - 外设 `UART0`/`VIRTIO0`/`PLIC`、`TRAMPOLINE` 与各进程内核栈一并映射。
- **硬件分页开关铁律（`main.c:19-21`：`kinit → kvminit → kvminithart`）**：
  - `kvminithart()` 通过 `w_satp(MAKE_SATP(kernel_pagetable))`（前后 `sfence_vma()` 冲刷 TLB）合上 CPU 硬件 MMU 分页总开关；
  - **开关一合，全 CPU 所有访存——包括操作系统内核自己——统统必须过当前 `satp` 页表安检**！因此 `end ~ PHYSTOP` 整片 128 MB 物理内存开机即 100% 在内核页表里 1:1 映射并交由内核托管（全部页表仅占 66 页 = 264 KB），否则启分页后首次 `kalloc()` 读 `r->next` 便会内核态缺页崩溃。用户进程申请内存时，由内核从自己托管的 `kalloc` 池批页并登记到该进程独立的用户页表（置 `PTE_U = 1`）。

### 7.4 2026-12-17 深度细节补遗（`satp` 位布局、`user.ld`、`56 位物理地址` 与 `PX` 两刀裁剪）

- **3 级 vs 4 级容量辨析**：每多 1 级满配上限 × 512——3 级（`xv6` RISC-V Sv39）上限 `512 GB`（`MAXVA = 256 GB`）；4 级（Linux x86-64）上限 `256 TB`（高 128 TB 内核、低 128 TB 用户）；5 级上限 `128 PB`。
- **`etext` vs `end`（`KERNBASE < etext < end < PHYSTOP`）**：二者均由 `kernel.ld` 在链接期动态生成（非硬编码），中间夹着内核 `.rodata`/`.data`/`.bss`（如 `kmem`、`proc[64]`）；`kvmmake` 按 `etext` 切权限（左 `R|X`、右 `R|W`），`kinit` 按 `end` 切空闲页避免把内核全局变量误切入 `freelist`。
- **`MAKE_SATP` 与 `w_satp` 硬件合闸（`riscv.h:246-256`）**：`SATP_SV39 = (8L << 60)` 将 `satp` 高 4 位 MODE 置为 `8`（开启 Sv39 3 级分页），低 44 位填入 `pagetable >> 12`（L2 根表物理页号），`csrw satp` 落地即掐断裸机直通电路，前后 `sfence_vma()` 确保页表落稳并冲刷 TLB。
- **虚拟地址 `va` 的 3 大源头与视角本质**：① 链接器在编译时排入 ELF（`user/user.ld:5` 实锤 `. = 0x0;`，内核 `kernel.ld:10` 为 `. = 0x80000000;`）；② `exec` 启动时写进 `sp` 寄存器的栈区；③ 运行时 `sbrk`/`uvmalloc` 顺 `p->sz` 追加的堆区。纯数字本身无虚实之分，取决于此刻 CPU `satp` 站在谁的页表视角。
- **64 位 Sv39 PTE 与 56 位物理地址边界**：RISC-V Sv39 物理地址上限 56 位（`64 PB`，高 8 位恒 `0`），64 位 PTE 布局为 `10 位保留(恒 0) + 44 位 PPN + 10 位开关`，因此 `PA2PTE` 净右移 2 位绝不会挤丢有效地址位。
- **`PX(level, va)` 两刀裁剪再验算（`va = 0xC0A07009` = `L2:3 | L1:5 | L0:7 | Offset:9`）**：页大小固定 `4096 B` 故低 `12` 位恒定为页内偏移；以 `PX(1, va)` 抠中间 `L1=5` 为例，先 `>> 21` 推掉右边 `L0(9)+Offset(12)`，再 `& 0x1FF`（9 个 `1` 遮光板）涂黑左边 `L2=3`，精准得 `5`。

### 7.5 2026-12-18 `vm.c` 全篇通读（521 行）与架构边界深挖

> 独立通读 `kernel/vm.c` 全 521 行（含末尾 `uvmdealloc`、`uvmclear`、`copyout`/`copyin`/`copyinstr` 与 `vmfault`/`ismapped`），围绕多项底层机制完成架构反问与闭环推演。

- **`pagetable_t` 指针切片本质（`riscv.h:384-385`）**：`typedef uint64 *pagetable_t` 只是步长为 8 字节的普通指针，C 语言中 `pagetable[idx]` 等价于 `*(pagetable + idx)` 且无运行时越界检查；安全边界依赖两大契约——底层 `kalloc()` 保证 4096 字节连续空间，`PX(level, va)` 末尾 `& 0x1FF` 保证下标恒落于 `0 ~ 511`，`512 × 8 = 4096` 严丝合缝。
- **`uvmdealloc()` 尾端缩容与 `sbrk` → `mmap` 演进动机（`vm.c:279-290`）**：
  - `xv6` 进程用户空间仅由单根连续水位线 `p->sz` 描述，缩容只能从堆尾回收；内部借 `PGROUNDUP(newsz)` 保护仍被使用的半截页，仅释放跨整页边界的尾部死页，同时兼作 `uvmalloc()` 扩容中途失败的事务回滚。
  - 对照 `user/umalloc.c`（`free()` 仅挂回用户态空闲链表、不调 `sbrk(-n)`）及真实 Linux `glibc malloc` 的堆顶“钉子户”碎片痛点，打通现代内核引入 `mmap`/`munmap`（支持 VMA 任意区间挖洞释放）与 `madvise(MADV_DONTNEED)` 的结构性动机。
- **`uvmunmap` + `freewalk` 自主复盘确认**：`uvmunmap` 清理叶子物理页（受 `do_free` 控制）并 `*pte = 0`；`freewalk` 自顶向下递归钻入、自底向上后序 `kfree` 回收空目录页，并设 `panic("freewalk: leaf")` 拦漏网叶子。
- **`uvmclear()`、Guard Page 与 CPU 硬件栈边界真相（`vm.c:361-369` & `exec.c:89-97`）**：
  - 名称里的 `clear` 为底层位操作术语（清零 `PTE_U` 位，原 xv6-x86 称 `clearpteu`），用于 `exec` 在用户栈底埋设 1 页 Guard Page（`PTE_V=1, PTE_U=0`）。
  - 主流 CPU 硬件并无内置栈底边界寄存器，`sp` 只是普通 64 位寄存器；操作系统借 MMU 必经的页表权限位把软件栈界限翻译成硬件禁区，做到正常函数调用零额外检查开销、溢出即触发 Page Fault 拦截（现代编译器大栈帧另配合 stack probe 防止一步跨过护卫页）。
- **`copyout` / `copyin` / `copyinstr` 视角与跨页表搬运（`vm.c:375-482`）**：
  - 命名严格站在内核内部视角：内核 → 用户为 `copyout`（Linux 称 `copy_to_user`），用户 → 内核为 `copyin`（Linux 称 `copy_from_user`）；`copyinstr` 为字符串特化版，逐字节拷贝直至遇 `'\0'` 或触顶 `max`。
  - 因内核执行时硬件 `satp` 挂载内核页表，无法直接解引用用户虚拟地址，必须手动调用 `walkaddr()` 查用户页表取得物理页地址 `pa0`，再借内核 1:1 映射 `memmove`（`copyout` 另校验 `PTE_W` 禁止覆盖只读代码段）。
- **`vmfault()` 延迟补票与 Guard Page 联动闭环（`vm.c:489-521`、`sysproc.c:54-63`、`trap.c:71-79`）**：
  - 区分 `uvmalloc()`（提前整段批发）与 `vmfault()`（给 `sys_sbrk` 懒分配白条按需单页补票，同时服务用户态缺页异常与 `copyout`/`copyin` 触发路径）。
  - 入口两道门禁：`va >= psz` 拦越界、`ismapped(pagetable, va)` 检查 `*pte & PTE_V` 拦已映射异常页——栈溢出踩中 `PTE_V=1, PTE_U=0` 的 Guard Page 时，正是靠 `ismapped()` 拒绝补票并交由 `usertrap()` 强杀进程。
- **阶段边界记录**：已完成 `vm.c` 静态源码全篇通读与底层因果推演，尚缺动态控制流（`swtch.S` 调度与 `trampoline.S`/`trap.c` 中断）以及 QEMU/GDB 实机改码验证。


