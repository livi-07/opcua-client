// ============================================================
// 第4步 B：订阅版客户端
//
// 核心思想：客户端先告诉服务器“监控ns=2;i=2”，随后不再主动Read，
// 服务器在采样值发生变化后，通过Publish响应发送DataChange通知。
// ============================================================

#include "open62541.h"

#include <chrono>
#include <cstdio>

using Clock = std::chrono::steady_clock;

static Clock::time_point g_startTime;
static unsigned int g_notificationCount = 0;

static double elapsedMs()
{
    const auto elapsed = Clock::now() - g_startTime;
    return std::chrono::duration<double, std::milli>(elapsed).count();
}

// 数据变化回调。
//
// 这个函数不是我们主动调用的，而是open62541收到DataChange通知后调用。
// 本例没有用到的参数省略了变量名，既保留函数签名，又避免未使用警告。
//
// 重要：同步客户端中，回调运行在调用UA_Client_run_iterate的线程里。
// 本例run_iterate在main线程调用，所以回调也在main线程执行；如果以后把
// run_iterate放到工作线程，回调才会随之运行在工作线程，不能直接更新UI。
static void onDataChange(UA_Client * /*client*/,
                         UA_UInt32 /*subscriptionId*/,
                         void * /*subscriptionContext*/,
                         UA_UInt32 /*monitoredItemId*/,
                         void * /*monitoredItemContext*/,
                         UA_DataValue *dataValue)
{
    // 防御性检查：通知指针可能为空；通知也可能只带状态而不带值。
    if (!dataValue || !dataValue->hasValue) {
        return;
    }

    // DataValue比Variant多一层：它可以同时携带值、状态码和时间戳。
    // 真正的Variant位于dataValue->value。
    if (!UA_Variant_hasScalarType(&dataValue->value,
                                  &UA_TYPES[UA_TYPES_DOUBLE])) {
        std::fprintf(stderr,
                     "[%9.1f ms] PUSH ignored: unexpected type\n",
                     elapsedMs());
        return;
    }

    const UA_Double temperature =
        *static_cast<UA_Double *>(dataValue->value.data);

    ++g_notificationCount;
    std::printf("[%9.1f ms] push#%02u T = %.1f\n",
                elapsedMs(), g_notificationCount, temperature);
}

int main()
{
    g_startTime = Clock::now();

    constexpr double requestedPublishingMs = 100.0;
    constexpr double requestedSamplingMs = 100.0;
    constexpr double runDurationMs = 15000.0;

    const char *url =
        "opc.tcp://127.0.0.1:4840/freeopcua/server/";
    const UA_NodeId temperatureNode = UA_NODEID_NUMERIC(2, 2);

    // 1. 订阅同样要先建立普通的OPC UA连接和Session。
    UA_Client *client = UA_Client_new();
    if (!client) {
        std::fprintf(stderr, "client alloc failed\n");
        return 1;
    }
    UA_ClientConfig_setDefault(UA_Client_getConfig(client));

    UA_StatusCode status = UA_Client_connect(client, url);
    if (status != UA_STATUSCODE_GOOD) {
        std::fprintf(stderr, "connect failed: %s\n",
                     UA_StatusCode_name(status));
        UA_Client_delete(client);
        return 1;
    }
    std::printf("connected, creating subscription...\n");

    // 2. 创建Subscription。
    // Subscription负责“多久组织并发送一批通知”，它本身还没有指定节点。
    UA_CreateSubscriptionRequest subscriptionRequest =
        UA_CreateSubscriptionRequest_default();
    subscriptionRequest.requestedPublishingInterval =
        requestedPublishingMs;

    UA_CreateSubscriptionResponse subscriptionResponse =
        UA_Client_Subscriptions_create(
            client,
            subscriptionRequest,
            nullptr, // Subscription上下文，本例不需要
            nullptr, // 状态变化回调，本例不需要
            nullptr  // 删除回调，本例不需要
            );

    status = subscriptionResponse.responseHeader.serviceResult;
    if (status != UA_STATUSCODE_GOOD) {
        std::fprintf(stderr, "create subscription failed: %s\n",
                     UA_StatusCode_name(status));
        UA_Client_disconnect(client);
        UA_Client_delete(client);
        return 1;
    }

    std::printf("subscription id = %u, publishing = %.1f ms\n",
                subscriptionResponse.subscriptionId,
                subscriptionResponse.revisedPublishingInterval);

    // requested表示“客户端希望”；revised表示“服务器最终批准”。
    // 服务器可以根据自身能力把100ms修订成其他数值。

    // 3. 创建MonitoredItem。
    // MonitoredItem才负责指定“监控哪个节点、多久采样一次”。
    UA_MonitoredItemCreateRequest monitoredItemRequest =
        UA_MonitoredItemCreateRequest_default(temperatureNode);
    monitoredItemRequest.requestedParameters.samplingInterval =
        requestedSamplingMs;

    UA_MonitoredItemCreateResult monitoredItemResult =
        UA_Client_MonitoredItems_createDataChange(
            client,
            subscriptionResponse.subscriptionId,
            UA_TIMESTAMPSTORETURN_BOTH,
            monitoredItemRequest,
            nullptr,      // MonitoredItem上下文，本例不需要
            onDataChange, // 收到变化通知时调用的函数
            nullptr       // 删除回调，本例不需要
            );

    status = monitoredItemResult.statusCode;
    if (status != UA_STATUSCODE_GOOD) {
        std::fprintf(stderr, "create monitored item failed: %s\n",
                     UA_StatusCode_name(status));
        UA_Client_disconnect(client);
        UA_Client_delete(client);
        return 1;
    }

    std::printf("monitored item id = %u, sampling = %.1f ms\n",
                monitoredItemResult.monitoredItemId,
                monitoredItemResult.revisedSamplingInterval);
    std::printf("waiting %.0f ms for data-change notifications...\n",
                runDurationMs);

    // 4. 驱动客户端事件循环。
    // run_iterate负责网络收发、Publish请求/响应和回调派发。
    // 如果不调用它，订阅虽然已创建，通知也不会被本程序处理。
    while (elapsedMs() < runDurationMs) {
        status = UA_Client_run_iterate(client, 200);
        if (status != UA_STATUSCODE_GOOD) {
            std::fprintf(stderr, "run_iterate failed: %s\n",
                         UA_StatusCode_name(status));
            break;
        }
    }

    std::printf("received %u notifications\n", g_notificationCount);

    UA_Client_disconnect(client);
    UA_Client_delete(client); // 客户端拥有的订阅和监控项随之释放
    return status == UA_STATUSCODE_GOOD ? 0 : 1;
}
