# 模块解耦与自定义功能编译说明

工程已通过单一清单文件实现模块解耦，后续用户端（GUI / 网页 / CLI）可直接读取清单、勾选功能并调用 `tools/build_addon.py` 生成精简的纯内存 `.so` 注入文件。

## 核心文件

| 文件 | 作用 |
| --- | --- |
| [`tools/features_manifest.json`](../tools/features_manifest.json) | 单一数据源：定义所有功能模块 `id`、中文名、分类、依赖 `requires`、是否需要内核模块 `requires_kmod`、预估 `.bss` 大小与预设 `profiles` |
| [`src/core/a7r3_features.h`](../src/core/a7r3_features.h) | 编译期 `A7R3_FEAT_*` 开关（默认全为 `1`，完全兼容原有构建命令） |
| [`src/modules/a7r3_feature_stubs.c`](../src/modules/a7r3_feature_stubs.c) | 仅在某个模块被禁用（`-DA7R3_FEAT_*=0`）时提供零开销空桩，未选模块的 `.c` 文件完全不参与编译，不占 `.text/.data/.bss` |
| [`tools/build_addon.py`](../tools/build_addon.py) | 支持 `--list-features`、`--profile`、`--features`，自动解析传递依赖并校验零未解析符号 |

## 常用命令

```bash
# 查看所有可选功能、依赖关系与预设
python tools/build_addon.py --list-features

# 默认完整版（等同 --profile full）
python tools/build_addon.py

# 使用预设（full / photo / video / lite）
python tools/build_addon.py --profile lite --out build/addon_lite.so

# 按需自由勾选（自动补全 requires 依赖，例如 pb_focus / menu_touch）
python tools/build_addon.py --features double_exp,lv_wave,radial_menu --out build/addon_custom.so
```

## 给用户端工具的接入建议

1. 启动时解析 `tools/features_manifest.json` 渲染功能勾选列表（可按 `category` 分组并展示 `bss_est_kb` 与 `requires_kmod` 标签）。
2. 若用户勾选了某个功能，自动联动勾选其 `requires` 字段中的依赖项。
3. 组装 `--features <id1,id2,...> --out <path>` 调用 `tools/build_addon.py`，零依赖改动即可产出经过符号校验的 `.so`。
