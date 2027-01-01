# KUAP 测试指南

本目录用于存放 KUAP 的单元测试和集成测试。测试只使用标准库 `<cassert>` 提供的 `assert` 做结果检查，并通过 CMake/CTest 编译、注册和运行。不得使用 GoogleTest、Catch2 等第三方测试框架或自定义断言宏。

`test/CMakeLists.txt` 通过 `kuap_add_assert_test` 把所有用例注册为独立的 CTest 测试，并在证书环境变量齐全时注册 TLS 集成测试。

## 测试原则

- 以根目录 [README.md](../README.md) 描述的协议和 `include/kuap/` 中的公开接口作为判断依据，测试公开行为，不依赖私有实现细节。
- 所有结果检查直接使用 `assert`，不引入第三方测试框架，也不额外封装 `ASSERT_*`、`EXPECT_*` 之类的宏。
- 不要把必须执行的业务逻辑或初始化写进 `assert` 表达式，因为定义 `NDEBUG` 后表达式不会求值。
- 每个测试文件编译为独立可执行文件并提供自己的 `main()`，使不同模块的状态相互隔离；某个模块断言失败时，其他模块仍可由 CTest 分别运行。
- 每个测试函数只验证一个明确行为，同时覆盖正常路径、边界值和错误路径，函数之间不依赖执行顺序。
- 用例不依赖固定端口、外网、预先存在的本地文件或前一个用例留下的状态。
- 协议未定义的行为（例如带 Body 的 `PING`/`PONG`、未定义标志组合）不要固化为测试契约；若实现选择拒绝或忽略，应另外在文档中明确。
- 如果实现与协议文档不一致，测试应先反映文档约定，再修复实现，不要为了通过而固化实现偏差。

## 环境与构建

项目已有 `debug` CMake preset，它使用 Ninja，并开启 `BUILD_TESTING` 和 `BUILD_EXAMPLES`。还需要本机提供：

- CMake 3.23 或更高版本
- Ninja
- 支持项目源码的 C++ 编译器
- `pkg-config`、Asio、OpenSSL（项目本身依赖）

测试不需要额外安装测试框架。

配置、构建并运行全部测试：

```bash
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
```

只构建和运行某个模块的测试：

```bash
cmake --build --preset debug --target frame_test
ctest --preset debug -R '^frame_test$' --output-on-failure
./build/debug/test/frame_test
```

列出当前已注册的 CTest 用例：

```bash
ctest --preset debug -N
```

如果不使用 preset，必须使用 `Debug` 等未定义 `NDEBUG` 的配置，否则 `assert` 会被编译器移除：

```bash
cmake -S . -B build/tests -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build/tests
ctest --test-dir build/tests --output-on-failure
```

## 目录与命名

测试文件按被测模块或源码目录组织，文件名采用小写蛇形命名，并以 `_test.cpp` 结尾。每个 `*_test.cpp` 都包含 `main()`，对应一个同名 CTest 用例。共享的测试替身放在 `test/helper/`。

```text
test/
├── CMakeLists.txt
├── README.md
├── helper/
│   └── fake_transport.h
├── buffer_test.cpp
├── frame_test.cpp
├── stream_test.cpp
└── net/
    ├── connection_test.cpp
    ├── eventloop_test.cpp
    ├── server_test.cpp
    └── tls_server_test.cpp
```

命名约定：

- CTest 名称与可执行文件名一致，例如 `buffer_test`、`frame_test`、`connection_test`。
- 单个测试文件内的用例写成匿名命名空间中的小写蛇形函数，例如 `serializes_big_endian_fields()`、`reassembles_interleaved_streams()`，由 `main()` 依次调用。
- 多个用例共享构造和清理逻辑时，使用 RAII fixture 类，在析构函数中释放资源；不要依赖全局变量保存跨用例状态。
- 辅助代码只放在 `test/` 下，生产库的目标不能反向依赖测试代码。

## CMake 接入

创建对应的测试源文件后，可在 `test/CMakeLists.txt` 中为每个模块注册一个可执行文件和一个 CTest 用例：

```cmake
function(kuap_add_assert_test name)
  add_executable(${name} ${ARGN})
  target_link_libraries(${name} PRIVATE kuap::kuap)
  target_compile_options(${name} PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall>
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wextra>
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wpedantic>
    $<$<CXX_COMPILER_ID:GNU,Clang>:-UNDEBUG>
  )
  add_test(NAME ${name} COMMAND ${name})
endfunction()

kuap_add_assert_test(buffer_test buffer_test.cpp)
kuap_add_assert_test(frame_test frame_test.cpp)
kuap_add_assert_test(stream_test stream_test.cpp)
kuap_add_assert_test(connection_test net/connection_test.cpp)
kuap_add_assert_test(eventloop_test net/eventloop_test.cpp)
kuap_add_assert_test(server_test net/server_test.cpp)
```

`-UNDEBUG` 用于确保 GCC/Clang 下 `assert` 始终生效，即使编译命令来自带有 `-DNDEBUG` 的配置。使用其他编译器时，也必须保证测试目标的编译参数中不存在 `NDEBUG`。

TLS 测试需要五个证书环境变量。仅在配置 CMake 时所需变量均已设置，才注册该 CTest 用例：

```cmake
if(NOT "$ENV{KEUNLAS_LOCALHOST_CRT}" STREQUAL ""
   AND NOT "$ENV{KEUNLAS_LOCALHOST_KEY}" STREQUAL ""
   AND NOT "$ENV{KEUNLAS_CA}" STREQUAL ""
   AND NOT "$ENV{KEUNLAS_CLIENT_CRT}" STREQUAL ""
   AND NOT "$ENV{KEUNLAS_CLIENT_KEY}" STREQUAL "")
  kuap_add_assert_test(tls_server_test net/tls_server_test.cpp)
  set_tests_properties(tls_server_test PROPERTIES LABELS tls)
endif()
```

环境变量是在 CMake 配置阶段读取的，修改证书变量后需要重新执行 `cmake --preset debug`。不要用直接 `return 0` 的方式假装跳过未配置的 TLS 测试。

## 最小示例

下面的 `test/frame_test.cpp` 对应根目录协议文档中的 DATA 帧头示例 `00 00 05 00 01 00 00 00 01`，并验证缓冲区过短时的错误码：

```cpp
#include <kuap/frame.h>

#include <array>
#include <cassert>
#include <system_error>

namespace {

void serializes_big_endian_fields() {
  const kuap::frame::header header{5, KUAP_TYPE_DATA, KUAP_FLAG_END_STREAM,
                                   1};
  std::array<unsigned char, KUAP_FRAME_HEADER_LENGTH> actual{};
  const std::array<unsigned char, KUAP_FRAME_HEADER_LENGTH> expected{
      0x00, 0x00, 0x05, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01};

  const auto ec = header.to_nstream(actual.data(), actual.size());

  assert(!ec);
  assert(actual == expected);
}

void rejects_short_buffer() {
  const kuap::frame::header header{0, KUAP_TYPE_PING, 0, 1};
  std::array<unsigned char, KUAP_FRAME_HEADER_LENGTH - 1> actual{};

  const auto ec = header.to_nstream(actual.data(), actual.size());

  assert(ec == std::make_error_code(std::errc::result_out_of_range));
}

}  // namespace

int main() {
  serializes_big_endian_fields();
  rejects_short_buffer();
}
```

断言失败时，进程会打印文件名、行号、函数名和失败的表达式并中止，CTest 将该模块标记为失败。

## 覆盖重点

建议先完成协议核心的同步单元测试，再补充连接层和网络层测试。

> **维护要求：** 完成并提交某个模块的测试后，请同步更新本文件，将该模块从“未完成”表移入“已完成”表，并按实际情况填写测试文件和已覆盖场景。不要只提交测试代码而遗漏这里的状态。

### 已完成

| 优先级 | 模块 | 测试文件 | 已覆盖场景 |
| --- | --- | --- | --- |
| P0 | `kuap::buffer` | `test/buffer_test.cpp` | 默认与自定义初始容量；`prepare` 复用、压缩与扩容；`max_size` 限制；`commit`/`consume` 越界；含 `0x00` 的二进制追加；`clear` 重置状态与限额 |
| P0 | `kuap::frame::header` | `test/frame_test.cpp` | 序列化与反序列化；3 字节 Body Length 和 4 字节 Stream ID 大端序；`0`、`1`、最大值边界；空指针、短缓冲区、超长 Body；`parse` 状态码；`is_valid_type` |
| P0 | `kuap::stream` | `test/stream_test.cpp` | 头部按 key 排序输出；重复 key 后值覆盖；字段名区分大小写；值含冒号或为空；两侧空白裁剪；忽略空行、无冒号行和空 key；强制 CRLF 行尾；多段头部合并；Body 覆盖、追加、二进制内容和预留容量 |
| P1 | `kuap::net::connection` | `test/net/connection_test.cpp` | 启动与关闭回调；帧拆分到达、多帧合并到达；多个流交错重组；`HEADER` 与 `DATA` 多帧合并；`END_STREAM`；零长度流；`PING` 请求与 `PONG` 响应；未定义帧类型跳过；发送队列、部分写入与写完成；EOF 后队列排空；高水位与读写暂停恢复；输入上限、读/关闭超时、主动关闭、写入错误和回调异常 |
| P2 | `kuap::net::eventloop` | `test/net/eventloop_test.cpp` | `post` 执行顺序；`graceful_quit` 排空已有任务；`stop`/`restart`；`eventloop_thread` 的启动和停止；线程池无 worker 回退与多 worker 轮询分配 |
| P2 | `kuap::net::server` | `test/net/server_test.cpp` | 启动、接受连接和停止；回调和连接限额向新连接传播；零 worker 与多 worker 模式；端口绑定失败；主动停止时活跃连接被关闭 |
| P2 | `kuap::net::tls` | `test/net/tls_server_test.cpp` | 双向认证 TLS 1.3 握手与 KUAP 数据/控制帧交换；缺少客户端证书被拒绝；握手超时；`close_notify` 双向关闭；五个证书环境变量齐全时才注册 CTest 用例 |

### 未完成

| 优先级 | 模块 | 建议文件 | 计划覆盖场景 |
| --- | --- | --- | --- |
| — | 暂无 | — | — |

### 连接层使用伪传输

`connection` 支持注入 `std::shared_ptr<transport_base>`。测试帧解析、流重组、背压和超时逻辑时，优先实现 `test/helper/fake_transport.h`，不要依赖真实 TCP 套接字：

- 保存读、写和关闭回调，由测试显式触发，以便逐步送入半帧、多帧或交错帧。
- 写操作可以只完成一部分字节，用于验证发送队列和 `write_complete` 回调。
- 在回调执行前保持调用方传入的缓冲区有效；需要避免递归时，把下一次完成操作 post 回 `eventloop`。
- 通过 `eventloop::io_ctx()` 的 `poll()`、`run_one()` 或 `run_for()` 推动事件，不要用固定时长的 `sleep` 等待状态变化。

`connection` 必须由 `std::shared_ptr` 管理，因为异步操作会持有 `shared_from_this()` 引用。`on_stream` 回调中的 `stream*` 只在回调执行期间有效，如需在回调外断言，应先复制需要的头部和 Body。

### 真实网络与 TLS 测试

- `net/server_test.cpp` 只使用本机回环地址，测试结束时关闭客户端、服务端和事件循环。当前 `server` 构造函数只接收端口、没有读取实际绑定端口的接口，测试不要硬编码常用端口；可优先用伪传输覆盖连接行为，端到端测试再把端口分配封装到 fixture 中并处理端口冲突。
- 当前 TLS 实现要求双向认证并限制为 TLS 1.3。TLS 测试通过以下环境变量设定位文件路径，不直接读取证书内容：

  | 环境变量 | 用途 | 使用方 |
  | --- | --- | --- |
  | `KEUNLAS_LOCALHOST_CRT` | 服务端证书链 | `kuap::net::tls::server` |
  | `KEUNLAS_LOCALHOST_KEY` | 服务端私钥 | `kuap::net::tls::server` |
  | `KEUNLAS_CA` | 校验客户端证书的 CA 证书 | 服务端与 TLS 客户端 |
  | `KEUNLAS_CLIENT_CRT` | 客户端证书链 | TLS 客户端 |
  | `KEUNLAS_CLIENT_KEY` | 客户端私钥 | TLS 客户端 |

  构造 `kuap::net::tls::server` 时，前三个变量必须存在；完整的双向 TLS 集成测试还需要 `KEUNLAS_CLIENT_CRT` 和 `KEUNLAS_CLIENT_KEY`。任一所需变量为空时，CMake 不注册 `tls_server_test`。
- 测试证书和私钥可以由测试临时生成，或由本地环境、CI secret 提供，不要将私钥提交到仓库。

## 新增测试流程

1. 明确要验证的协议条款或公开接口行为，先写出最小输入和期望结果。
2. 在对应模块的 `*_test.cpp` 中添加用例函数，并用 `assert` 检查结果；记得在 `main()` 中调用。
3. 如果新增了测试文件，在 `test/CMakeLists.txt` 中用 `kuap_add_assert_test` 注册目标。
4. 格式化修改过的测试文件：

   ```bash
   clang-format -i test/<新增或修改的文件>
   ```

5. 先运行目标用例，再运行完整测试集：

   ```bash
   cmake --build --preset debug --target frame_test
   ctest --preset debug -R '^frame_test$' --output-on-failure
   ctest --preset debug
   ```

6. 用例通过后，立即更新本文件“覆盖重点”中的“已完成”和“未完成”表，把对应模块移到“已完成”并同步实际测试文件与覆盖场景。
7. 确认测试不依赖执行顺序，重复运行仍能得到相同结果；异步测试结束后没有遗留线程、定时器或未关闭的套接字。

测试应能稳定复现失败：在修复实现前，用例应当因为期望的行为未满足而触发 `assert`，而不是因为端口冲突、时间不足或前一个用例留下的状态而失败。
