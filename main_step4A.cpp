// ============================================================
// 第4步 A：轮询版客户端
//
// 核心思想：客户端每隔1秒主动发送一次Read请求。
// 无论值有没有变化，这个请求都会发出去。
// ============================================================

#include "open62541.h"

#include <chrono>  // steady_clock、milliseconds
#include <cstdio>  // std::printf
#include <thread>  // std::this_thread::sleep_for

// steady_clock只会向前走，不受用户修改系统时间或NTP校时影响，
// 因此适合测量“经过了多久”。它不适合表示年月日时间。
using Clock = std::chrono::steady_clock;

static Clock::time_point g_startTime;

// 返回程序启动后经过的毫秒数。
static double elapsedMs()
{
    const auto elapsed = Clock::now() - g_startTime;
    return std::chrono::duration<double, std::milli>(elapsed).count();
}

int main()
{
    g_startTime = Clock::now();

    constexpr int pollCount = 15;       // 总共读取15次
    constexpr int pollIntervalMs = 1000; // 两次读取间隔1秒

    const char *url =
        "opc.tcp://127.0.0.1:4840/freeopcua/server/";

    // 数字型NodeId：ns=2;i=2，对应Temperature变量。
    const UA_NodeId temperatureNode = UA_NODEID_NUMERIC(2, 2);

    // 1. 创建并配置客户端。
    UA_Client *client = UA_Client_new();
    if (!client) {
        std::fprintf(stderr, "client alloc failed\n");
        return 1;
    }
    UA_ClientConfig_setDefault(UA_Client_getConfig(client));

    // 2. 只连接一次。轮询不是每次都重新建立TCP和Session，
    // 而是在同一个连接上反复发送Read请求。
    UA_StatusCode status = UA_Client_connect(client, url);
    if (status != UA_STATUSCODE_GOOD) {
        std::fprintf(stderr, "connect failed: %s\n",
                     UA_StatusCode_name(status));
        UA_Client_delete(client);
        return 1;
    }

    std::printf("connected, polling every %d ms\n", pollIntervalMs);

    bool allReadsSucceeded = true;

    for (int index = 0; index < pollCount; ++index) {
        // 每一轮创建一个干净的Variant，读取后马上clear。
        // 这样“一次读取对应一次资源生命周期”，最容易理解和排错。
        UA_Variant value;
        UA_Variant_init(&value);

        // 轮询的本质就在这一行：每次循环都主动发送Read请求。
        status = UA_Client_readValueAttribute(
            client, temperatureNode, &value);

        if (status == UA_STATUSCODE_GOOD &&
            UA_Variant_hasScalarType(&value,
                                     &UA_TYPES[UA_TYPES_DOUBLE])) {
            const UA_Double temperature =
                *static_cast<UA_Double *>(value.data);

            std::printf("[%9.1f ms] poll#%02d  T = %.1f\n",
                        elapsedMs(), index + 1, temperature);
        } else if (status != UA_STATUSCODE_GOOD) {
            allReadsSucceeded = false;
            std::fprintf(stderr,
                         "[%9.1f ms] poll#%02d failed: %s\n",
                         elapsedMs(), index + 1,
                         UA_StatusCode_name(status));
        } else {
            allReadsSucceeded = false;
            std::fprintf(stderr,
                         "[%9.1f ms] poll#%02d failed: unexpected type\n",
                         elapsedMs(), index + 1);
        }

        UA_Variant_clear(&value);

        // 最后一次读取完成后就直接退出，不再多等待1秒。
        if (index + 1 < pollCount) {
            std::this_thread::sleep_for(
                std::chrono::milliseconds(pollIntervalMs));
        }
    }

    UA_Client_disconnect(client);
    UA_Client_delete(client);
    return allReadsSucceeded ? 0 : 1;
}
