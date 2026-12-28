#pragma once

#include <cstdio>
#include <cstring>
#include "cJSON.h"

// for testing with embeded file
extern const char deviceInfoJson[] asm("_binary_deviceinfo_json_start");

enum class DeviceRoleDefault : uint8_t { hub, module, test, norole };
enum class LogLevel : uint8_t { debug, release, nolog };

struct DeviceInfo
{
    char name[32] = "noname_device";
    double version = -1;
    DeviceRoleDefault role = DeviceRoleDefault::norole;
    LogLevel logLevel = LogLevel::nolog;
};

void loadDeviceInfo(DeviceInfo &out, const char *path)
{
    cJSON *root = cJSON_Parse(path);
    // if (!root) {
    //     return DeviceInfoError::badJson;
    // }
    // DeviceInfoError err = DeviceInfoError::none;

    const cJSON *name = cJSON_GetObjectItem(root, "name");
    const cJSON *version = cJSON_GetObjectItem(root, "version");
    const cJSON *role = cJSON_GetObjectItem(root, "deviceRoleDefault");
    const cJSON *logLevel = cJSON_GetObjectItem(root, "logLevel");

    if (cJSON_IsString(name)) {
        strlcpy(out.name, name->valuestring, sizeof(out.name));
    }
    if (cJSON_IsNumber(version)) {
        out.version = version->valuedouble;
    }
    if (cJSON_IsString(role)) {
        if (strcmp(role->valuestring, "hub") == 0)
            out.role = DeviceRoleDefault::hub;
        else if (strcmp(role->valuestring, "module") == 0)
            out.role = DeviceRoleDefault::module;
        else if (strcmp(role->valuestring, "test") == 0)
            out.role = DeviceRoleDefault::test;
    }
    if (cJSON_IsString(logLevel)) {
        if (strcmp(logLevel->valuestring, "debug") == 0)
            out.logLevel = LogLevel::debug;
        else if (strcmp(logLevel->valuestring, "release") == 0)
            out.logLevel = LogLevel::release;
    }

    cJSON_Delete(root);
};