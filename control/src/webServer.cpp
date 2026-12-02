/**
 * @file webServer.cpp
 * @brief Implementation of LittleFS mount + static web UI serving (see webServer.h).
 */
#include "webServer.h"

#include <ESPAsyncWebServer.h>
#include <LittleFS.h>
#include <esp_log.h>

#include "gprintf.h"
#include "hardware.h"

static AsyncWebServer gHttpServer(HTTP_SERVER_PORT);

/**
 * @brief Replies 404 to any request that does not match a file under control/data/.
 *
 * @param[in] request The unmatched incoming request.
 */
static void handleNotFound(AsyncWebServerRequest *request)
{
    request->send(404, "text/plain", "Not found");
}

bool webServerInit(void)
{
    bool fsMounted = LittleFS.begin(true /* format if mount fails */);

    if (fsMounted)
    {
        gDBG("LittleFS mounted\n");
    }
    else
    {
        gDBG("LittleFS mount FAILED - web UI will not be served\n");
    }

    /* ESPAsyncWebServer's static handler always probes for a "<file>.gz" sibling before
     * falling back to the plain file; LittleFS logs that expected miss as an ESP-IDF "[E]"
     * error on every single request even though the fallback succeeds. That log comes from
     * the framework's own internal logger (esp_log), not from gprintf/gDBG/gPSU, so it can
     * only be silenced at that source. */
    esp_log_level_set("vfs_api", ESP_LOG_NONE);

    gHttpServer.serveStatic("/", LittleFS, "/").setDefaultFile("index.html");
    gHttpServer.onNotFound(handleNotFound);
    gHttpServer.begin();

    gDBG("HTTP server listening on port %u\n", (unsigned)HTTP_SERVER_PORT);

    return fsMounted;
}
