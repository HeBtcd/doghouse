<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/hero-dark.svg">
  <source media="(prefers-color-scheme: light)" srcset="assets/hero-light.svg">
  <img alt="doghouse" src="assets/hero-dark.svg" width="100%">
</picture>

# doghouse

[English](README.md) / [简体中文](README.zh-CN.md)

纯头文件 C++20 确定性仿真库：分页写时复制时间线、`PersistentMap` 子树差分、`Dual<K>` 前向自动微分、Adam 与 MAP-Elites。设计参考 Kyle Kukshtel 的 [Your Game Is A Harness](https://kylekukshtel.com/ai-harness-engineering-game-development-claude-code)。

* 纯函数状态转移 `State + Command + Data -> Result<State>`，显式传入指令、随机数与规则数据
* 分页 CoW `Timeline`（`fork`、`rewind`、`seek`、`evaluate`、`refold`），分支间共享历史页
* `PersistentMap` 跳过共享子树做差分，`IndexedDeltaView` 按步读取稀疏变化
* `Dual<K>` 前向自动微分、保序并行批处理、Adam 与 MAP-Elites
* `dogpark` 战斗与弹簧镜头示例、C API（`capi.h`），可选接 [`okdiff`](https://github.com/HeBtcd/okdiff) 帧序列比对

## 快速开始

CMake 3.20+，C++20。链接 `dog_core` 或编译示例与测试：

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
ctest --test-dir build --output-on-failure && ./build/dogpark_demo
```

```cpp
#include <dog/timeline.hpp>

// 实现 initial(Data) -> State 与 transition(State, Command, Data) -> Result<State>
dog::Timeline<Move> run(2);
run.push(1);
run.push(1);                        // state == 4

auto alt = run.fork(1);             // 第 1 步 CoW 分叉
alt->push(-1);                      // alt == 0，父分支状态不变

auto replayed = run.evaluate(2, 3); // 原输入按 speed=3 重放 -> 6
```

[`tests/core.cpp`](tests/core.cpp) · [`examples/dogpark/`](examples/dogpark/main.cpp) · [`dynamics`](https://github.com/HeBtcd/dynamics) · [MIT](LICENSE)
