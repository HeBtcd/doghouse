# doghouse

[English](README.md) / [简体中文](README.zh-CN.md)

纯头文件 C++20 确定性游戏仿真库，脱离 Unity / Unreal 也能直接运行并分叉回放玩法逻辑。

* 玩法写成纯函数 `State + Command + Data -> Result<State>`，输入显式传入，每次重放结果一致
* 分页 CoW `Timeline`（`fork`/`rewind`/`seek`/`evaluate`/`refold`）在分支间共享历史页，切出去试错也不改原时间线
* `PersistentMap` 对比状态时跳过共享子树，`IndexedDeltaView` 按步提取稀疏变化
* 支持 `Dual<K>` 前向自动微分、保序并行批处理，以及 Adam 和 MAP-Elites 参数搜索
* 附带 `dogpark` 战斗与弹簧镜头 demo、C API（`capi.h`），也可接 [`okdiff`](https://github.com/HeBtcd/okdiff) 做帧序列比对

## 快速开始

需要 CMake 3.20+ 和 C++20。接入 `dog_core` 或直接编译 demo 与测试：

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
ctest --test-dir build --output-on-failure && ./build/dogpark_demo
```

```cpp
#include <dog/timeline.hpp>

// 实现 initial(Data) -> State 与 transition(State, Command, Data) -> Result<State>
dog::Timeline<Move> run(2);
run.push(1);
run.push(1);                      // state == 4

auto alt = run.fork(1);           // 第 1 步写时复制分叉
alt->push(-1);                    // alt == 0，原时间线不变

auto fast = run.evaluate(2, 3);   // 原输入按 speed=3 重放 -> 6
```

更多例子见 [`tests/core.cpp`](tests/core.cpp)、[`examples/dogpark/`](examples/dogpark/main.cpp) 与 [`dynamics`](https://github.com/HeBtcd/dynamics)。[MIT](LICENSE)。
