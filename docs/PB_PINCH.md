# 回放双指缩放 (`a7r3_pb_pinch.c` / `a7r3_pb_pinch_core.c`)

> 状态：**代码完成、宿主机自测通过、尚未真机验证**。本页同时列出真机验证清单与已知风险，务必先读「10. 已知风险」一节再上机。

## 1. 来源与移植策略

手势识别与事件合成移植自 [sony-a7r3-research/a7r3-full-touch](https://github.com/sony-a7r3-research/a7r3-full-touch)（V17）的 pinch 引擎：

| 上游文件 | 本仓库对应 | 说明 |
| --- | --- | --- |
| `touch-core/src/pinch.c` / `pinch.h` | `src/modules/a7r3_pb_pinch_core.c` / `.h` | 纯状态机，1:1 行为移植（阈值、去重、超时、取消语义完全一致），无任何 OS 依赖 |
| `touch-core/src/pinch_dispatch.cpp` | `src/modules/a7r3_pb_pinch.c` 的 `pb_dispatch_step()` | Sony 事件 ABI 与 8 块分配布局改写为静态缓冲（本工程禁止堆分配与 C++） |
| `touch-core/src/pb_held_gui.c` | `pb_gui_observe()` / `pb_gui_same()` / `pb_gui_fence_ok()` | 「GUI 队列空闲 + `mouse0` 按住 + 记录证据」证明 |
| `touch-core/src/image_lease.c`、`pinch_capture.c`、`runtime_pinch.inc` | `pb_context()` / `pb_view_manager()` | 上游用 `viewUnified3.so` 的 4x 画布归属证明 + 图像租约；本工程没有该载荷与 SHA 认证链，改用本仓库已验证的回放全局量与 view manager 拓扑替代（见第 6 节差异表） |

上游是「整机 UI 触摸接管 + 手势引擎」，本仓库是「纯 RAM 原生菜单扩展」。因此**只移植照片回放里的双指张合**，其余（菜单触摸、单指 AF、双击缩放）保持原厂行为：

- 触摸消息**不会被吞掉**：`a7r3_input.c` 的 `QID_TP_MAIN` 分支只是只读旁路，原生消息仍然照原样交给原厂处理，所以取景对焦、双击放大、单指拖动全部照旧。
- 不修改 `.text`，不写 NAND/flash，仅 RAM；断电即恢复。

## 2. 数据通路

```
OSAL QID_TP_MAIN (0x007b0026) 每帧触控消息
        │  w[0]=source  w[1]=packed xy  w[2]=state  w[3]=flags|ticks<<16
        ▼
a7r3_input.c 只读旁路 ──► a7r3_tp_sample_cb（输入线程，仅入队，不做任何判定）
        ▼
SPSC 环形缓冲 g_ring[64]（1 生产者 / 1 消费者，head/tail 单向递增）
        ▼
a7r3_pb_pinch_tick()（工作线程，15/25 ms 一次，`pp_state` 只在此线程被访问）
        ├─ pp_feed()            逐样本喂状态机
        ├─ pp_motion_pending()  双指且已越过张合阈值？
        ├─ pp_plan()            生成一步动作计划
        ├─ pb_context(x2) + pp_plan_current() + pb_gui_fence_ok()   派发前二次独立证明
        └─ pb_dispatch_step()   合成 0x130d3003 / 0x130d3004 并调用原生 view dispatch
```

坐标由 `a7r3_input.c` 现有的 `calibrate_touch()`（读取 `InfraTp` 对象的 `0x58/0x5c` 宽高、轴翻转与缩放字段）换算到 `0..639 × 0..479` 面板坐标，与菜单触摸模块共用同一套校准。

## 3. 手势判定（与上游逐条一致）

| 参数 | 值 | 含义 |
| --- | --- | --- |
| `min_span` | 24 px | 两指初始跨度下限（`基线 = d²`） |
| 放大阈值 | `64 × d² ≥ 81 × baseline²` | 跨度 ≥ 1.125 倍基线 → 放大一步 |
| 缩小阈值 | `81 × d² ≤ 64 × baseline²` | 跨度 ≤ 0.889 倍基线 → 缩小一步 |
| `rate_ms` | 128 ms | 两步之间的最小间隔（节流） |
| `max_gap_ms` | 512 ms | 样本间断超过该值即取消手势 |
| 触点上限 | 2 | 第三个触点按下即取消，绝不猜测 |
| 画面范围 | `x∈[0,639] y∈[0,479]` | 越界样本判为不可信并取消 |
| 时间戳 | 15 位、16 ms 步进 | `(t - last) & 0x7fff ≥ 0x4000` 视为过期/乱序 |
| 基线 re-anchor | 每步成功后 | 以当前跨度为新基线，连续张合可逐步放大/缩小 |

每完成一步立即把当前跨度设为新基线，因此一次连续张开会被切分为多个原厂放大档位，正是原厂 `ZoomParameter` 的 18 档台阶行为。

## 4. 门控条件（任一不满足即拒绝，绝不“猜”）

派发前必须同时满足：

1. **打字视图**：view manager 栈顶视图 id 必须等于 `211`（`ViewZoomPb`，即照片放大视图）。
2. **回放为单张静态照片**：`viewUnified2` 全局 `+0x00a6cd2c` 的 `& 0xf0` 掩码 == `0x10`，`+0x00a6cd53`（视频回放）== 0。
3. **无原生浮层**：同一状态字与 `0x2 | 0x4000 | 0x800000 | 0x08000000 | 0x10000000`（弹窗 / caution / 删除确认 / 提示）无交集。
4. **放大面板已打开**：`+0x00a6cd36` != 0。
5. **扩展菜单未打开**：`a7r3_menu_touch_menu_open()` == 0（本工程自己的第 7 大类界面中不接管手势）。
6. **GUI 队列空闲**：`libObj+0x0129f448/4c/50`（count/head/tail）全为 0，`window_system+0x4b0` 的 `mouse0` 按键状态 == 1，且 `+0x0129ee60` 活动 GUI 记录指向 `mouse0`、记录类型 == 3。
7. **触摸来源可信**：样本 `w[0]` 曾出现 `0x11013001`（`A7R3InfraInputEvent` 的按触点样本源）或 `0x11013008`（双指原始帧 ID）之一；两种都视为同一条硬件触控链路。
8. **双指跨度稳定**：`pp_held_count() == 2`，且距最后一个样本 ≤ `max_gap_ms`。

其中 1/2/4 直接复用了本仓库已真机验证的「回放对焦点」模块（`a7r3_pb_focus.c`）使用的同一批地址与掩码，6 是上游 `pb_held_gui` 的等价证明，7/8 来自手势状态机。

## 5. 事件合成

Sony 事件结构与上游 `pinch_dispatch.cpp` 完全一致，全部使用静态缓冲（无 malloc）：

| 结构 | 大小 | 布局 |
| --- | --- | --- |
| `SonyEvent` | 16 B | `uint32 *refs; uint32 id; uint8 dest, category, pad[2]; void *params;` |
| `SonyParams` | 20 B | `void *vector; uint32 *refs; uint8 *sorted; uint32 *next; uint8 *flag;` |
| `SonyVector` | 12 B | `void **begin, **end, **capacity;` |

- `id`：放大 `0x130d3004`、缩小 `0x130d3003`（`0x13 <view_id 0xD3=211> <参数>`）。
- `dest = 4`（view 目标单元），`refs` 计数 = 1，`*next = 1`。
- 派发用 `libObj+0x008326c9(vm, event)`，随后 `libObj+0x0082cffb(event)` 释放事件资源。
- 方向可通过编译宏 `A7R3_PB_PINCH_SWAP_DIRECTION`（`a7r3_pb_pinch.c` 顶部）翻转；若真机上“张开变小、捏合变大”，把它改为 `1` 重新编译即可，无需改逻辑。

## 6. 与上游实现的差异（以及为什么）

| 上游机制 | 本仓库做法 | 原因 |
| --- | --- | --- |
| 通过 `viewUnified3.so` + `ViewZoomPbToInstance` 做 4x 画布归属证明（`pinch_capture.c` 的 21 个 enable 槽 + 双向 hit 测试） | 用 view manager 栈顶 id == 211 + 回放全局量 + GUI 队列证据替代 | 本工程不加载额外 `.so` 载荷、不做 SHA 认证链；211 与回放全局量在本仓库回放模块里已真机验证 |
| 图像租约（`pi_key` 88 B，JPEG type 5 / RAW type 15、目录/文件名、代次） | 未移植（`image_cookie` 恒为 1） | 该租约的作用是防止“换图后误放大旧图”；本工程的门控要求放大面板处于打开状态，换图时面板会关闭 → 门控自然失效 |
| 20 ms UI 定时器栅栏（`rt_fence_guard` / `pb_timer_add`，在 UI 线程回调内派发） | 在工作线程同一 tick 内完成「二次 pb_context + pp_plan_current + GUI 栅栏」后直接派发 | 本工程没有 UI 定时器基础设施；改用同 tick 二次证明，缩短“证明 → 派发”窗口 |
| `dlopen` 载荷 + SHA-256 fail-closed | 无载荷；每次使用前 `a7r3_pm_readable()` 校验后直接读 | 本工程是单 `.so` 直接注入 `im.elf` |
| 单指也参与识别（`allow_single_entry` 可配） | 固定为 0，单指永远不触发 | 单指必须完全归原生（对焦/拖动/双击缩放） |

## 7. 菜单开关

「拓展菜单」→ 第 2 页 → **回放双指缩放**（第 11 项）。

- 默认**关闭**，`恢复全部默认设置` 也会把它关掉；开关状态仅存 RAM，重启回到关闭。
- 关闭时：观察者仍然注册但直接丢弃样本，不做任何判定与派发；`pp_cancel()` 清空手势状态。

## 8. 日志

`/tmp_bt/addon.log` 中的专用前缀：

| 日志 | 含义 |
| --- | --- |
| `SDK_PINCH_S1=` | 打开开关后进入安装路径，第一行打点 |
| `SDK_PINCH_S2=` / `S3=` | `libObj.so` / `viewUnified2.so` 基址（开机时已缓存） |
| `SDK_PINCH_S4=` | `viewUnified2 + 0xa6cd2c` 的当前回放状态字 |
| `SDK_PINCH_S5=` | 状态清零完成 |
| `SDK_PINCH_S6=` | 识别器初始化完成 |
| `SDK_PINCH_S7=` | `installed=1`，即将挂 TP 观测回调 |
| `SDK_PINCH_S8=` | 观测回调已挂接 |
| `SDK_PINCH_HOOKS=1` | 模块安装成功（偏移/可读性校验通过） |
| `SDK_PINCH_RESTORED=1` | 退出时已卸载 |
| `SDK_PINCH_EN=` | 开关切换 |
| `SDK_PINCH_SRC=` | 观察到的触控 `w[0]` 来源值（最多 6 种，用于确认真机来源是 `0x11013001` 还是 `0x11013008`） |
| `SDK_PINCH_CT=` | 观察到的触点 id 位掩码（`w[3] & 0xF`，用于确认 OSAL 是否按触点分别投递） |
| `SDK_PINCH_TOP=` | view manager 栈顶视图 id 变化（应为 `211`） |
| `SDK_PINCH_GATE=` | 门控状态字打包变化：`kind<<24 | zoom<<16 | overlay<<8 | menu` |
| `SDK_PINCH_STEP=` | 成功派发一步，值为 `2`（放大）/ `3`（缩小） |
| `SDK_PINCH_SAMPLES/STEPS/REJECTS/DROPS` | 累计样本数 / 成功步数 / 门控拒绝数 / 环形缓冲溢出丢弃数 |

排查顺序：先看 `SRC` 与 `CT`（确认样本真的按触点到达），再看 `TOP`（应停在 211），最后看 `REJECTS` 与 `GATE`（判断是哪一道门控拦下）。

## 9. 构建与自测

```bash
# 1) 宿主机语法检查（无需 ARM 工具链，TCC/clang/gcc 均可）
python tests/host/check_host_syntax.py

# 2) 状态机单元测试（46 项断言），任选一个可用的 C 编译器
mkdir -p build
tcc -std=c99 -Wall -I src/modules tests/test_pb_pinch_core.c \
    src/modules/a7r3_pb_pinch_core.c -o build/test_pb_pinch_core.exe
./build/test_pb_pinch_core.exe

# 3) 官方 ARM 交叉构建（需要 LLVM ≥16 + firmware/lib/*-2.11.2.so）
python tools/a7r3_addon_console.py build

# 3b) 无 LLVM / 无 firmware/lib 时的兜底构建（需要 zig 0.13+）
python tools/build_addon_zig.py --zig /path/to/zig
```

`tests/test_pb_pinch_core.c` 覆盖：默认参数、单指永不触发、张/合各一步、128 ms 节流、上下文变化取消、缺少动作标志拒绝、512 ms 断流取消、抬指结束手势、未知来源取消、第三触点拒绝、越界坐标拒绝。

### 9.1 兜底构建（`tools/build_addon_zig.py`）

官方脚本要求相机固件里导出的 `libc/libdl/libpthread-2.11.2.so` 与 LLVM 工具链，两者都不在仓库里。兜底脚本用 zig 自带的 clang + lld 完成同样的交叉编译，并对产物做了三处工程处理：

| 处理 | 原因 |
| --- | --- |
| 优先链接 `firmware/lib/{libc,libpthread,libdl}-2.11.2.so` | 与官方 `tools/build_addon.py` 一致：真实运行库带版本信息，产物得到 `pthread_create@GLIBC_2.4` 与 `.gnu.version/_r` 节，和原厂构建的引用形态相同（`firmware/lib` 缺失时才退回合成 SONAME 桩库） |
| 链接后删除 `DT_RELCOUNT (0x6ffffffa)` | lld 在有 `-z now` 时总写该标签，而相机的 glibc 2.11.2 需逐条应用 `R_ARM_RELATIVE`（模块未被 prelink）；官方 `tools/build_addon.py` 也拒绝 `(RELCOUNT)` |
| `--version-script={ local: *; }` + `-Wl,-s` + `-Wl,--gc-sections` | 隐藏 zig 自动链入的 compiler_rt/libm 符号（否则会导出约 500 个 `__aeabi_*`），并裁掉未被 tab7 入口引用的 `src/legacy/` 专用代码 |
| `-mcpu=cortex_a9-neon -mno-implicit-float` + 产物 SIMD 扫描 | **真机重启的直接原因**：只写 `-mcpu=cortex_a9` 时 LLVM 会用 NEON 的 `vld1/vst1` 展开结构体清零/拷贝，而相机进程并未启用 VFP/NEON 单元，执行第一条 NEON 指令即 `SIGILL` → `im.elf` 崩溃 → 机身重启。`-fno-vectorize -fno-slp-vectorize` 管不到这条路径（它来自内联 memcpy/memset lowering），必须同时去掉 `cortex_a9` 的 `neon` 特性；脚本构建完成后会扫描所有可执行节里的 `0xED/0xEE/0xF2/0xF3/0xF4` 高字节并断言为 0（`0xEF` 是 `svc`，不算） |

已生成的兜底产物：`build/demo_native_tab7_ram.so`，`106,480 bytes`，SHA-256 `c5fe835a8f3d72f589222332b6f1a9b27bf3fa7c47e870e39f4f2795d43e81bc`，`e_type=3 / e_machine=40`，`DT_NEEDED=libc.so.6,libpthread.so.0,libdl.so.2`，导出符号 0 个，未定义符号为 `memset`、`memmove` 与 `pthread_create`（都由相机运行库提供），版本需求含 `GLIBC_2.4`，可执行节中 VFP/NEON 指令数为 **0**。与 `prebuilt/` 的 `v2.2.2` 产物相比 `.text` 为 83,784 B（原 78,236 B，多出的是 pinch 模块），`.bss` 为 2,250,000 B（原 3,475,544 B，差额是被 `--gc-sections` 裁掉的 `g_saved_linear/g_saved_morton`，仅 `src/legacy/` 入口使用）。

**杜绝 VFP/NEON（v2.3.2 起）**：`v2.3.1` 及更早的 zig 兜底构建里，`pp_feed`（12 条）、`pp_plan`（4 条）、`pb_pinch_tp_observer`（4 条）、`pp_default_config` / `pp_init`（各 2 条）内联了 `vld1.32/vst1.32`，这些函数只在「打开回放双指缩放」之后才会执行，因此表现为**开机正常、一开该功能就重启**；更早的非懒加载构建则在开机挂接时就会重启。修复方式是编译期去掉 NEON 特性（`-mcpu=cortex_a9-neon`）并加 `-mno-implicit-float`，构建脚本再对产物做一次机器码扫描，命中即让构建失败。上游 `touch-core/build_core.py:200-226` 用 `-mcpu=cortex_a9 -marm -mfloat-abi=soft -Os`，`-Os` 下 LLVM 不会做这种按尺寸优化的内联展开，所以上游构建天然不含 NEON；本工程用 `-O2` 才踩到。若以后换回官方 LLVM 构建，同样建议保留该扫描（`clang -march=armv7-a -mfloat-abi=soft` 默认不带 NEON，正常情况下应为 0）。

**懒加载（v2.3 起）**：模块不再在开机时安装。`a7r3_pb_pinch_set_enabled(1)` 只置一个 `g_start_pending` 请求位，真正的 `a7r3_pb_pinch_install()`（注册 TP 观测回调）由工作线程下一次 `a7r3_pb_pinch_tick()` 完成；因此未打开该菜单项时，开机钩子集合与内置的 10 项版本完全相同。关闭菜单项会立即取消手势并停止入队，但钩子保留（再次打开不需要重新挂接）。

**输入回调只做拷贝（v2.3.1 起）**：`nm_osal_rcv_hook` 里的 TP 观测只把 4 个字塞进 SPSC 环形队列，不调用 `a7r3_pm_readable()`、不读 native 对象、不写日志。原先把 `calibrate_touch()` 放在回调里，每次触摸采样都会去抢 maps 锁、每 10 ms 重读一次 `/proc/self/maps`，等于在输入线程里做毫秒级工作，已被移到工作线程的 `a7r3_pb_pinch_tick()`。菜单打开期间 tick 直接丢弃样本并保持识别器空闲。

## 10. 已知风险与真机验证清单

**风险 1（最高）：派发线程。** 上游在 UI 线程的 20 ms 定时器回调里派发；本工程在**工作线程**里调用 `libObj+0x008326c9`。若该函数只是把事件投递进 view 队列（结构里的引用计数暗示这一点），则工作线程调用是安全的；若它会同步回调视图对象，则与原厂 UI 线程存在竞争风险。真机若出现花屏/卡死/重启，应首先把 `pb_dispatch_step()` 改到 `a7r3_fb.c` 的 ioctl 钩子（`0xc0048211/12` 分支，原厂渲染线程）里执行 —— 那里已有本工程「回放对焦点叠绘」的成熟先例。

**风险 2：多触点投递格式。** 本移植假设 OSAL 对每个触点分别投递一条消息，`w[1]` 为该触点坐标、`w[3]` 低 4 位为触点 id（上游 README 的 ABI 注记）。若真机 `w[3]` 的 id 恒定或 `w[1]` 只是“最新点”，则双指永远凑不齐 `held == 2`。此时 `SDK_PINCH_CT=` 只会出现单位掩码，需要改为按坐标距离分配伪触点（预留改动点：`pb_feed_sample()`）。

**风险 3：放大视图 id。** 211（`0xD3`）来自上游对同版本固件（v3.10）的逆向结论。若真机 `SDK_PINCH_TOP=` 显示进入放大后不是 211，需要按实际值调整 `PP_VIEW_ZOOM_PB` 与事件 id 里的参数段。

**风险 4：行为预期。** 由于门控要求“放大面板已打开”，**双指只能调整已进入的放大视图，不能从 100% 起始进入放大**。进入放大仍用原厂方式（双击屏幕或按放大键），随后即可双指连续张合。

上机验证步骤：

1. 注入并打开「拓展菜单」→ 第 2 页 → 打开「回放双指缩放」。
2. 退出菜单，进入照片回放，双击进入放大视图。
3. `tail -f /tmp_bt/addon.log`，确认出现 `SDK_PINCH_SRC=0x11013001` 或 `SDK_PINCH_SRC=0x11013008`，以及 `SDK_PINCH_TOP=211`、`SDK_PINCH_CT=`。
4. 双指张开：应逐档放大，日志出现 `SDK_PINCH_STEP=2`；双指捏合：逐档缩小，`SDK_PINCH_STEP=3`。
5. 单指拖动：必须与原厂完全一致（只平移，不缩放）。
6. 删除照片 / 打开 DISP 信息 / 打开菜单：不得误触发（`REJECTS` 增长，`STEPS` 不增长）。
7. 关闭开关后重复步骤 4：不得再有任何 `STEPS` 增长。
8. 退出工具（`quit`）后确认 `SDK_PINCH_RESTORED=1`，再拍一张、回放、放大：仍为原厂行为。

## 11. 安全边界

- 不改 `.text`，不写 flash / NAND，不 `dlclose`，全部状态在 `/tmp_bt` tmpfs 与本进程 RAM。
- 只读旁路：任何情况下都不吞、不改写触摸消息；单指路径完全不经手。
- 所有原生地址在使用前经 `a7r3_pm_readable/writable` 校验，拓扑不符即整体放弃（fail-closed），绝不“盲写”。
- 触点上限 2、越界坐标拒绝、512 ms 断流取消、128 ms 节流：避免误触发与连发。
- 卸载顺序在 `demo_native_tab7.c` 内保证：先关开关、再摘观察者、再 `a7r3_input_remove()`。

## 12. 真机实测边界与最终行为（v2.4）

### 12.1 结论：按住期间不能派发，只能「攒档 + 静止补发」

在 ILCE-7RM3 v3.10 上，合成 `0x130d3003` / `0x130d3004` 倍率步进事件时，
**双指按住、触控流还在动的时候派发第二档会打坏画面/视图系统**（花屏或重启）。
与档间隔无关（64/100/125/128/140/150/250 ms 全炸），也与事件块生命周期无关
（已排除 use-after-free：事件块延迟 500 ms 释放仍复现）。原厂拨轮快转变焦则完全正常，
说明固件本身能处理高频步进，冲突点是「画布被触摸捕获且触控流活跃」时的动画重入。

判定实验：在放大视图里用调试钩子直接连发 3 档（间隔 150 ms，全程无手指）→ 不重启，
说明事件内容与节奏都合法，只有「按住 + 触摸流活跃」这个组合会崩。

因此 v2.4 的正式机制是：

1. 双指按住期间，第一档立即派发（这一步实测安全）；
2. 之后每跨过阈值只**记入队列**（上限 18，等于原厂 `ZoomParameter` 全量档位）；
3. **手指静止 150 ms** 后，在按住状态下以 50 ms/档补发队列（触控流静止 → 无动画冲突）；
4. 手指一移动立即停止补发，抬手后继续把剩余档位发完；
5. 一次手势最多 18 档（100% → 800%），缩小同理。

### 12.2 与上游的差异（为什么上游能连发）

上游 a7r3-full-touch V17 在 `ViewSystem + 0x14` 的原生输入回调里拿每触点 24 B
`A7R3InfraInputEvent`，再经 UI 线程 20 ms 定时器栅栏派发，倍率步进与原厂动画时序对齐。
本机固件上该回调**只投递按键事件**（实测 `SDK_PINCH_CALLS=2`、`EVID=0x17004001`，
触摸 `EV=0`），固件定时器回调也**从不投递**（`SDK_PINCH_ARM=0x1` 有、`FIRE0` 无），
因此本移植只能从 OSAL 触摸队列旁路观测，并在 UI 帧回调里派发。
旁路事件与原厂动画时序不同步，这就是「连发必炸」的根源，不是参数没调好。

### 12.3 安全前提

- 画布归属证明（`pb_capture_ok`：`get_widget` + `hit_test` 四点命中 + `mouse[2..4]`
  一致 + 子画布 vtable/owner 211）必须在派发前成立；
- GUI 队列 `count/head/tail == 0`、`buttons == 1`；
- 产物必须 `vfp/simd words in exec sections: 0`（本机 im.elf 未开 FPU，任何
  VFP/NEON 指令都会 SIGILL 重启）。

## 13. v2.5：改走原厂拨轮消息（彻底绕开视图事件）

第 12 节的「攒档 + 静止补发」虽然能用，但它仍然在**合成视图事件**，所以永远
带着「触控流活跃时重入原厂倍率动画」这个天花板：连发必炸、手感被拖慢。
v2.5 换了一条完全不同的落地方式：

- 手势识别（`a7r3_pb_pinch_core.c` 的双指跨度状态机）保持不变；
- 跨过阈值后**不再合成 `0x130d3003` / `0x130d3004` 事件**，而是注入一格
  **前拨轮的原始输入消息**：
  ```
  w0 = 0x10000016   (前拨轮)
  w1 = 0
  w2 = +0x18 (放大一档) / -0x18 (缩小一档)   -> 0x18 / 0xffffffE8
  w3 = 0
  ```
  按下一条 + 12 ms 后一条 `w2 = 0` 的松开消息，走 `a7r3_input_send_raw4()`
  → OSAL 主输入队列，和真实拨轮消息同一条路。
- 这个代码是实测抓包得到的：在回放放大画面里转前拨轮，`a7r3_input` 的按键
  观察器记录到 `0x10000016 / w2 = 0xFFFFFFE8`（-24）与 `w2 = 0` 交替；注入
  10 格可以稳定地把画面缩小，且相机不重启。

为什么这条更安全：原厂把拨轮消息交给**它自己的 UI 线程**处理，倍率状态机、
动画、重绘全部在原生上下文里完成；我们只往输入队列投一条消息，不进入视图
系统、不持有事件块、不参与引用计数。

对应代码：`dst-menu/src/modules/a7r3_pb_pinch.c` 的 `pb_dial_step()` 与
`pb_zoom_commit()`；`dst-menu/src/core/a7r3_input.c` 的 `a7r3_input_send_raw4()`。
旧的 `pb_dispatch_step()`（8 块事件构造 + `obj+0x008326c9` 派发）保留在文件里
作为历史参考，但**不在任何主路径上**。

限幅仍为 400%（`PP_ZOOM_MAX_IDX 11`）：更高倍率下原厂 JPEG 渲染明显变慢，
继续加档只会让手感变差，而不是变得更好。

## 14. v2.6：按张合幅度成比例映射（丝滑版）

第 13 节的「一档一格拨轮」虽然安全，但手感是「跳档」：必须张开 4% 才进一档，
快速张开时又会被节流拖住。v2.6 把它换成**成比例伺服**：

- 双指落下的瞬间记录一次基线（`g_srv_span2` = 当时两指间距平方、`g_srv_base` = 当前档位）；
- 之后每收到一个触点样本就重算目标档位：

  ```
  target = base + (span2 - span0) * 10 / span0        // 间距每涨 10%，进约 1 档
  target = clamp(target, 0, 11)                       // 400% 上限
  ```

- 当前档位朝 `target` 逐档追，**45 ms/档**（拨轮注入间隔），追平即停；
- 手指停住 → `target` 不变 → 画面停；手指收拢 → `target` 变小 → 自动往回退档。

因此它天然是「捏多少、放多少」并且**双向自纠**：多退了一档会立刻补回来，
不会像阈值跳档那样越捏越偏。

实现位置：`dst-menu/src/modules/a7r3_pb_pinch.c` 的 `pb_servo_track()` /
`pb_servo_update()`（由 tick 的样本排空循环逐样本调用）。阈值识别器
（`a7r3_pb_pinch_core.c`）仍然在跑，用于画布/视图门控，但不再产生档位。

实测（ILCE-7RM3 v3.10）：慢速张开 `SDK_PINCH_SRV=…` / `SDK_PINCH_SRVS=…`
逐档递增，画面平滑跟随，退档同样跟手，未出现重启。

## 15. v2.7：最终实现（拨轮注入 + 增量比例伺服）

`0xC63`（`106,480` 字节，SHA-256 `c5fe835a...`）是当前的主线，它彻底不再向视图系统投递任何事件：

1. **输出**：只向主输入队列投一条前拨轮消息（`w0=0x10000016`，`w2=+0x18` 放大 / `-0x18` 缩小，12 ms 后跟一条 `w2=0` 松开），倍率步进、动画、重绘全部由原厂在自己的 UI 线程完成。
2. **量化**：每一帧用 `pb_log2_q8(s2, prev2)`（`256*log2`）累加到 `g_srv_acc`，每 `±256` 走一档，系数 `PP_ZOOM_MAX_IDX/3`。即约 13% 间距变化 = 一档，**张多少走多少、收多少退多少**，不存在起点基线、也没有绝对映射跳变。
3. **节流**：`g_last_step_ms` 限 40 ms/档；拨轮注入必须给原厂动画留时间。
4. **触点宽容**：`PP_CONTACT_GRACE_MS = 150`。这块屏双指是交替上报的，某根手指静止时会短暂不报；宽限内用它最后的位置继续算间距，避免手势被误判为“掉了一根”而重置。
5. **不再用 `g_zoom_idx` 做刹车**：它会因双击放大、手拧拨轮而漂移；100%/800% 两端由固件自己夹紧。
