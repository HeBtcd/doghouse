# doghouse

[English](README.md) / [简体中文](README.zh-CN.md)

在游戏引擎外重放一场对局。记录一次操作，就可以从某一步分叉，试另一种走法，也可以保留原操作，换一套规则重算。

## 运行战斗示例

需要 CMake 3.20 或更高版本、支持 C++20 的编译器，以及用于 C 接口测试的 C 编译器。在仓库根目录运行以下命令。

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
./build/dogpark_demo
```

三组测试分别覆盖仿真内核、战斗场景和 C 接口。[Dogpark](examples/dogpark/main.cpp) 演示五组实验。第四组固定战斗指令，改变移动、攻击和镜头参数，比较原始对局与重算后的累计伤害。耗时取决于运行环境。

## 试两种不同的改动

用 CMake 链接仅含头文件的 `dog_core`，或把 `include/` 加入头文件搜索路径。下面的角色以速度 2 前进两步，到达位置 4。让分支的第二步改为后退，角色回到 0。保留原来的两步，把速度改成 3 重算，角色到达 6。原始轨迹保持不变。

```cpp
#include <dog/timeline.hpp>

struct Movement {
    using State = int;
    using Data = int;
    using Command = int;
    using Output = void;

    static State initial(Data) { return 0; }
    static dog::Result<State> transition(State x, Command direction, Data speed) {
        return {x + direction * speed};
    }
};

int main() {
    dog::Timeline<Movement> run(2);
    if (!run.push(1) || !run.push(1)) return 1;

    auto alternate = run.fork(1);
    if (!alternate || !alternate->push(-1)) return 1;
    auto faster = run.evaluate(2, 3);
    return run.head() == 4 && alternate->head() == 0
        && faster && faster->state == 6 ? 0 : 1;
}
```

[Machine](include/dog/world.hpp) 只检查 `initial` 和 `transition` 的签名。凡是会改变结果的时间间隔、随机选择和外部观测都要显式记录。读取隐藏的全局状态可能导致回放分歧。

## 如何操作历史

| 目的 | [Timeline](include/dog/timeline.hpp) |
| --- | --- |
| 查看状态 | `seek(0)` 取初始状态。指令和执行结果从第 1 步起算，越界时返回空值。 |
| 尝试另一条指令 | `fork(n)` 共享历史页，修改分支不影响其他分支。`rewind(n)` 截去当前分支第 n 步之后的记录。 |
| 比较规则 | `evaluate(n, data)` 重算前 n 步，不改动记录。`refold(data)` 重建当前时间线的检查点。 |
| 从存档继续 | `Timeline<M>::from(state, data)` 固定起始状态。普通时间线会按新规则重新生成起始状态。 |

一次 `push` 记录一次状态转移。时间线会复制 span 指令，空批次也占一步。其他类型的指令需要自行持有重放所需的数据。默认每 64 步建立检查点，间隔为零时禁用。

## 查看运动轨迹

可选子模块 [okdiff](https://github.com/HeBtcd/okdiff) 需要 Zig 0.17。请使用空的帧目录，下面的命令适用于 POSIX shell。

```sh
git submodule update --init okdiff
(cd okdiff && zig build -Doptimize=ReleaseFast)
./build/dogpark_demo --dump-frames frames
./okdiff/zig-out/bin/okdiff --trace frames trail.png --json
```

Dogpark 输出 40 张 256 × 128 的 PNG。okdiff 将它们合成一张轨迹图，并返回整段序列的统计量，例如活跃像素数 `activePixels` 和反复跳变的像素数 `reversalPixels`。

## 继续阅读

- [内核测试](tests/core.cpp) 演示回放、稀疏变更和指定初始状态。[持久化映射](include/dog/map.hpp) 比较时会跳过共享子树。
- [批量计算](include/dog/batch.hpp) 按输入顺序返回结果。[参数搜索](include/dog/solve.hpp) 提供 MAP-Elites 和 Adam。部分 C++ 标准库的并行实现需要 TBB。
- [C 接口](examples/dogpark/dog/capi.h) 可驱动战斗示例。用 `dog_default_data()` 初始化规则。只构建内核时传入 `-DDOGHOUSE_BUILD_DOGPARK=OFF`。
