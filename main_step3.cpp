// ============================================================
// 第一个 OPC UA 客户端：连接服务端 -> 读取一次温度 -> 断开
//
// 这一步只学习最小闭环，暂时不加入循环、订阅和图形界面。
// ============================================================

// open62541 合并版的唯一头文件。
// UA_Client、UA_Variant、UA_StatusCode 等类型和函数都声明在这里。
#include "open62541.h"

// 用于 std::cout 和 std::cerr，分别输出普通信息和错误信息。
#include <iostream>

// 用于 std::string，保存服务端地址。
#include <string>

int main()
{
    // Endpoint URL：OPC UA 服务端的完整连接地址。
    //
    // opc.tcp  ：使用 OPC UA TCP 二进制协议。
    // 127.0.0.1：服务端就在本机。
    // 4840     ：OPC UA 常用端口。
    // /freeopcua/server/：服务端配置的路径，必须与服务端一致。
    const std::string url =
        "opc.tcp://127.0.0.1:4840/freeopcua/server/";

    // -------------------- 1. 创建客户端对象 --------------------

    // UA_Client_new 在堆上创建一个客户端对象，并返回它的指针。
    // 它保存连接状态、安全通道、Session、配置等运行时信息。
    //
    // 这是 C 库，没有 C++ 智能指针替我们释放；成功创建后，最后必须
    // 调用 UA_Client_delete(client)。
    UA_Client *client = UA_Client_new();

    // 内存分配失败时会返回空指针。继续使用空指针会导致程序崩溃，
    // 所以使用前先检查。
    if (!client) {
        std::cerr << "client alloc failed\n";
        return 1; // 非0退出码表示程序执行失败。
    }

    // UA_Client_getConfig：取得这个客户端内部的配置对象。
    // UA_ClientConfig_setDefault：填入默认配置，例如超时、日志以及
    // SecurityPolicy=None。它与当前无加密的 Python 服务端匹配。
    UA_ClientConfig *config = UA_Client_getConfig(client);
    UA_ClientConfig_setDefault(config);

    // -------------------- 2. 连接服务端 ------------------------

    // open62541 的函数通常返回 UA_StatusCode。
    // UA_STATUSCODE_GOOD 的数值为0，表示成功；其他值说明具体失败原因。
    //
    // url 是 std::string；open62541 是 C API，需要 const char *，
    // 因此使用 c_str() 取得以 '\0' 结尾的 C 字符串。
    UA_StatusCode status = UA_Client_connect(client, url.c_str());

    if (status != UA_STATUSCODE_GOOD) {
        // UA_StatusCode_name 把状态码转换成可读名称，例如
        // BadConnectionRefused、BadTimeout，方便定位问题。
        std::cerr << "connect failed: "
                  << UA_StatusCode_name(status) << '\n';

        // client 已经创建，即使连接失败也必须释放。
        UA_Client_delete(client);
        return 1;
    }

    std::cout << "connected: " << url << '\n';

    // -------------------- 3. 读取温度节点 ----------------------

    // UA_Variant 是 OPC UA 的“通用值容器”。
    // 它不只保存数据，还保存数据类型、数组长度等信息。
    // 因此 OPC UA 客户端不需要像 Modbus 那样猜字节代表哪种类型。
    UA_Variant value;

    // 局部变量 value 此时还没有合法的内部状态。
    // init 会把内部指针和长度等字段初始化好；不初始化就直接使用，
    // 后续函数可能访问垃圾指针。
    UA_Variant_init(&value);

    // NodeId = ns=2;i=2：
    //   2（第一个参数）表示命名空间索引 namespace index；
    //   2（第二个参数）表示数字标识符 identifier。
    // UA_NODEID_NUMERIC(2, 2) 会构造这个数字型 NodeId。
    //
    // readValueAttribute 读取的是该节点的 Value 属性，结果写进 value。
    status = UA_Client_readValueAttribute(
        client,
        UA_NODEID_NUMERIC(2, 2),
        &value);

    // 读取数据必须做两层检查：
    // ① 服务调用是否成功；
    // ② 返回值是不是预期的标量 Double。
    //
    // “标量”表示单个值，不是数组；UA_TYPES_DOUBLE 是 OPC UA Double。
    if (status == UA_STATUSCODE_GOOD &&
        UA_Variant_hasScalarType(&value,
                                 &UA_TYPES[UA_TYPES_DOUBLE])) {
        // value.data 的类型是 void *，因为 Variant 可以保存任意类型。
        // 已经确认它是 Double 后，才能安全地转换成 UA_Double *。
        // 最前面的 * 对指针解引用，取得真正的温度数值。
        const UA_Double temperature =
            *static_cast<UA_Double *>(value.data);

        std::cout << "Temperature = " << temperature << '\n';
    } else if (status != UA_STATUSCODE_GOOD) {
        // 第一层失败：服务器没有成功返回节点值。
        std::cerr << "read failed: "
                  << UA_StatusCode_name(status) << '\n';
    } else {
        // 服务调用成功，但节点类型不是预期的 Double。
        // 将这种情况单独提示，可以避免把错误类型强制转换后读出乱码。
        std::cerr << "read failed: unexpected data type\n";
        status = UA_STATUSCODE_BADTYPEMISMATCH;
    }

    // -------------------- 4. 清理资源 --------------------------

    // Variant 可能拥有动态内存，例如字符串、数组或复杂结构。
    // clear 会释放它内部拥有的资源。
    // 生命周期规律：UA_Variant_init <-> UA_Variant_clear。
    UA_Variant_clear(&value);

    // 主动关闭 Session、SecureChannel 和 TCP 连接。
    UA_Client_disconnect(client);

    // 释放客户端对象本身。
    // 生命周期规律：UA_Client_new <-> UA_Client_delete。
    UA_Client_delete(client);

    // 成功返回0，读取失败返回1，方便操作系统或脚本判断运行结果。
    return status == UA_STATUSCODE_GOOD ? 0 : 1;
}
