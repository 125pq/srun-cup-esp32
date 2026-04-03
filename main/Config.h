#pragma once

#if __has_include("Config.local.h")
#include "Config.local.h"
#endif

#ifndef SRUN_USERNAME
#define SRUN_USERNAME "YOUR_USERNAME"
#endif

#ifndef SRUN_PASSWORD
#define SRUN_PASSWORD "YOUR_PASSWORD"
#endif

#ifndef SRUN_OPERATOR_SUFFIX
#define SRUN_OPERATOR_SUFFIX "auto"
#endif

#ifndef SRUN_AC_ID
#define SRUN_AC_ID "1"
#endif

#ifndef SRUN_BASE
#define SRUN_BASE "https://login.cup.edu.cn"
#endif

#ifndef SRUN_LOGIN_PATH
#define SRUN_LOGIN_PATH "/cgi-bin/srun_portal"
#endif

#ifndef SRUN_IP_OVERRIDE
#define SRUN_IP_OVERRIDE ""
#endif

static const char *WIFI_SSID_CANDIDATES[] = {
    "CUP-WLAN",
    "CUP-CMCC",
};
static const size_t WIFI_SSID_CANDIDATE_COUNT = sizeof(WIFI_SSID_CANDIDATES) / sizeof(WIFI_SSID_CANDIDATES[0]);

static const bool WIFI_STATUS_MONITOR_DEFAULT = true;
static const uint32_t WIFI_STATUS_PRINT_INTERVAL_MS = 5000;

#ifndef SRUN_DEBUG_PARAMS
#define SRUN_DEBUG_PARAMS 1
#endif
