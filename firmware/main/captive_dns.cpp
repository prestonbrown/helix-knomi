// SPDX-License-Identifier: GPL-3.0-or-later
#include "captive_dns.h"
#include "setup_qr.h"
#include "esp_netif.h"

#include "dns_reply.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"

namespace knomi::hw {

namespace {

constexpr const char* kTag = "dns";
constexpr uint32_t kPortalIp = kSetupIpHostOrder;
bool g_started = false;

void dns_task(void*) {
    const int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(53);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (sock < 0 || bind(sock, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0) {
        ESP_LOGE(kTag, "cannot bind UDP 53");
        if (sock >= 0) close(sock);
        g_started = false;
        vTaskDelete(nullptr);
        return;
    }
    ESP_LOGI(kTag, "captive DNS answering every name with %s", kSetupIp);
    uint8_t in[512], out[512 + 16];
    for (;;) {
        sockaddr_in from = {};
        socklen_t flen = sizeof from;
        const int n = recvfrom(sock, in, sizeof in, 0, reinterpret_cast<sockaddr*>(&from), &flen);
        if (n <= 0) continue;
        const size_t m = build_dns_reply(in, static_cast<size_t>(n), kPortalIp, out, sizeof out);
        if (m) sendto(sock, out, m, 0, reinterpret_cast<sockaddr*>(&from), flen);
    }
}

}  // namespace

void captive_dns_start() {
    if (g_started) return;
    g_started = true;
    xTaskCreate(dns_task, "captive_dns", 4096, nullptr, 4, nullptr);
}

}  // namespace knomi::hw
