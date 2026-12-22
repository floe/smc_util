/*
 * Apple System Management Control (SMC) Utility - Windows implementation
 *
 * Uses the AppleSMC device exposed by the Apple Boot Camp driver:
 *     \\.\APPLESMC
 *
 * This file is separate from smc_util.c because the latter uses IOKit.
 * Build with build_windows.bat from an x64 Native Tools Command Prompt.
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#define VERSION "1"

#define IOCTL_SMC_READ_KEY       0x220000u
#define IOCTL_SMC_WRITE_KEY      0x220004u
#define IOCTL_SMC_READ_INDEX     0x220008u
#define IOCTL_SMC_READ_KEYINFO   0x22000Cu

#define SMC_KEY_LEN 4
#define SMC_DATA_LEN 32

#define DATATYPE_FPE2   "fpe2"
#define DATATYPE_UINT8  "ui8 "
#define DATATYPE_UINT16 "ui16"
#define DATATYPE_UINT32 "ui32"
#define DATATYPE_CHARSTAR "ch8*"

enum {
    OP_NONE,
    OP_LIST,
    OP_READ,
    OP_READ_FAN,
    OP_WRITE
};

#pragma pack(push, 1)
typedef struct {
    uint8_t dataSize;
    uint32_t dataType;
    uint8_t dataAttributes;
} SMCKeyInfo;

typedef struct {
    uint32_t key;
    uint8_t dataSize;
} SMCReadRequest;

typedef struct {
    uint32_t key;
    uint8_t dataSize;
    uint8_t bytes[SMC_DATA_LEN];
} SMCWriteRequest;
#pragma pack(pop)

typedef struct {
    char key[SMC_KEY_LEN + 1];
    uint32_t dataSize;
    char dataType[SMC_KEY_LEN + 1];
    uint8_t bytes[SMC_DATA_LEN];
} SMCVal;

static HANDLE smcHandle = INVALID_HANDLE_VALUE;

/* Windows is little-endian: this gives the driver the four key bytes in
 * memory order, e.g. "F0Ac" becomes bytes 46 30 41 63. */
static uint32_t keyToRaw(const char key[SMC_KEY_LEN])
{
    uint32_t raw;
    memcpy(&raw, key, SMC_KEY_LEN);
    return raw;
}

static void rawToKey(uint32_t raw, char key[SMC_KEY_LEN + 1])
{
    memcpy(key, &raw, SMC_KEY_LEN);
    key[SMC_KEY_LEN] = '\0';
}

static uint32_t readBigEndian(const uint8_t *bytes, uint32_t size)
{
    uint32_t value = 0;
    uint32_t i;

    if (size > 4)
        size = 4;

    for (i = 0; i < size; ++i)
        value = (value << 8) | bytes[i];

    return value;
}

static double readFPE2(const SMCVal *value)
{
    return (double)readBigEndian(value->bytes, value->dataSize) / 4.0;
}

static int SMCOpen(void)
{
    smcHandle = CreateFileW(L"\\\\.\\APPLESMC",
                            GENERIC_READ | GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE,
                            NULL,
                            OPEN_EXISTING,
                            FILE_ATTRIBUTE_NORMAL,
                            NULL);

    if (smcHandle == INVALID_HANDLE_VALUE) {
        DWORD error = GetLastError();
        fprintf(stderr,
                "Error: cannot open \\\\.\\APPLESMC (Windows error %lu).\n"
                "The AppleSMC Boot Camp driver may be missing/stopped, or another\n"
                "SMC utility may already have the device open. Check: sc query AppleSMC\n",
                (unsigned long)error);
        return 0;
    }

    return 1;
}

static void SMCClose(void)
{
    if (smcHandle != INVALID_HANDLE_VALUE) {
        CloseHandle(smcHandle);
        smcHandle = INVALID_HANDLE_VALUE;
    }
}

static int SMCReadKeyInfo(uint32_t key, SMCKeyInfo *info)
{
    DWORD bytesReturned = 0;

    memset(info, 0, sizeof(*info));
    if (!DeviceIoControl(smcHandle,
                         IOCTL_SMC_READ_KEYINFO,
                         &key, sizeof(key),
                         info, sizeof(*info),
                         &bytesReturned, NULL))
        return 0;

    return bytesReturned == sizeof(*info);
}

static int SMCReadKey(const char *key, SMCVal *value)
{
    uint32_t rawKey;
    SMCKeyInfo keyInfo;
    SMCReadRequest request;
    DWORD bytesReturned = 0;

    if (strlen(key) != SMC_KEY_LEN)
        return 0;

    memset(value, 0, sizeof(*value));
    memcpy(value->key, key, SMC_KEY_LEN);
    rawKey = keyToRaw(key);

    if (!SMCReadKeyInfo(rawKey, &keyInfo))
        return 0;

    if (keyInfo.dataSize > SMC_DATA_LEN)
        return 0;

    value->dataSize = keyInfo.dataSize;
    memcpy(value->dataType, &keyInfo.dataType, SMC_KEY_LEN);
    value->dataType[SMC_KEY_LEN] = '\0';

    if (keyInfo.dataSize == 0)
        return 1;

    request.key = rawKey;
    request.dataSize = keyInfo.dataSize;

    if (!DeviceIoControl(smcHandle,
                         IOCTL_SMC_READ_KEY,
                         &request, sizeof(request),
                         value->bytes, sizeof(value->bytes),
                         &bytesReturned, NULL))
        return 0;

    return bytesReturned == keyInfo.dataSize;
}

static int SMCWriteKey(const SMCVal *value)
{
    uint32_t rawKey;
    SMCKeyInfo keyInfo;
    SMCWriteRequest request;
    uint8_t response = 0;
    DWORD bytesReturned = 0;
    DWORD inputSize;

    if (strlen(value->key) != SMC_KEY_LEN ||
        value->dataSize == 0 || value->dataSize > SMC_DATA_LEN)
        return 0;

    rawKey = keyToRaw(value->key);
    if (!SMCReadKeyInfo(rawKey, &keyInfo))
        return 0;

    if (keyInfo.dataSize != value->dataSize) {
        fprintf(stderr, "Error: key %s expects %u byte(s), got %lu.\n",
                value->key, (unsigned int)keyInfo.dataSize,
                (unsigned long)value->dataSize);
        return 0;
    }

    memset(&request, 0, sizeof(request));
    request.key = rawKey;
    request.dataSize = (uint8_t)value->dataSize;
    memcpy(request.bytes, value->bytes, value->dataSize);
    inputSize = (DWORD)(5u + value->dataSize);

    if (!DeviceIoControl(smcHandle,
                         IOCTL_SMC_WRITE_KEY,
                         &request, inputSize,
                         &response, sizeof(response),
                         &bytesReturned, NULL))
        return 0;

    return bytesReturned == sizeof(response);
}

static int SMCReadKeyByIndex(uint32_t index, char key[SMC_KEY_LEN + 1])
{
    uint32_t rawKey = 0;
    DWORD bytesReturned = 0;

    if (!DeviceIoControl(smcHandle,
                         IOCTL_SMC_READ_INDEX,
                         &index, sizeof(index),
                         &rawKey, sizeof(rawKey),
                         &bytesReturned, NULL) ||
        bytesReturned != sizeof(rawKey))
        return 0;

    rawToKey(rawKey, key);
    return 1;
}

static uint32_t SMCReadIndexCount(void)
{
    SMCVal value;

    if (!SMCReadKey("#KEY", &value)) {
        fprintf(stderr, "Error: could not read #KEY.\n");
        return 0;
    }

    return readBigEndian(value.bytes, value.dataSize);
}

static void printBytesHex(const SMCVal *value)
{
    uint32_t i;

    printf("(bytes");
    for (i = 0; i < value->dataSize; ++i)
        printf(" %02x", value->bytes[i]);
    printf(")\n");
}

static void printVal(const SMCVal *value)
{
    printf("  %s  [%-4s]  ", value->key, value->dataType);

    if (value->dataSize == 0) {
        printf("no data\n");
        return;
    }

    if (strcmp(value->dataType, DATATYPE_UINT8) == 0 ||
        strcmp(value->dataType, DATATYPE_UINT16) == 0 ||
        strcmp(value->dataType, DATATYPE_UINT32) == 0) {
        printf("%u ", (unsigned int)readBigEndian(value->bytes, value->dataSize));
    }
    else if (strcmp(value->dataType, DATATYPE_FPE2) == 0) {
        printf("%.0f ", readFPE2(value));
    }
    else if (strcmp(value->dataType, DATATYPE_CHARSTAR) == 0) {
        char text[SMC_DATA_LEN + 1];
        memcpy(text, value->bytes, value->dataSize);
        text[value->dataSize] = '\0';
        printf("%s ", text);
    }

    printBytesHex(value);
}

static void SMCPrintAll(void)
{
    uint32_t totalKeys = SMCReadIndexCount();
    uint32_t i;

    for (i = 0; i < totalKeys; ++i) {
        char key[SMC_KEY_LEN + 1];
        SMCVal value;

        if (SMCReadKeyByIndex(i, key) && SMCReadKey(key, &value))
            printVal(&value);
    }
}

static void SMCPrintFans(void)
{
    SMCVal value;
    uint32_t totalFans;
    uint32_t i;

    if (!SMCReadKey("FNum", &value)) {
        fprintf(stderr, "Error: could not read FNum.\n");
        return;
    }

    totalFans = readBigEndian(value.bytes, value.dataSize);
    printf("Total fans in system: %lu\n", (unsigned long)totalFans);

    for (i = 0; i < totalFans; ++i) {
        char key[SMC_KEY_LEN + 1];

        printf("\nFan #%lu:\n", (unsigned long)i);

        snprintf(key, sizeof(key), "F%luAc", (unsigned long)i);
        if (SMCReadKey(key, &value))
            printf("    Actual speed : %.0f Key[%s]\n", readFPE2(&value), key);

        snprintf(key, sizeof(key), "F%luMn", (unsigned long)i);
        if (SMCReadKey(key, &value))
            printf("    Minimum speed: %.0f\n", readFPE2(&value));

        snprintf(key, sizeof(key), "F%luMx", (unsigned long)i);
        if (SMCReadKey(key, &value))
            printf("    Maximum speed: %.0f\n", readFPE2(&value));

        snprintf(key, sizeof(key), "F%luSf", (unsigned long)i);
        if (SMCReadKey(key, &value))
            printf("    Safe speed   : %.0f\n", readFPE2(&value));

        snprintf(key, sizeof(key), "F%luTg", (unsigned long)i);
        if (SMCReadKey(key, &value))
            printf("    Target speed : %.0f\n", readFPE2(&value));

        if (SMCReadKey("FS! ", &value) && value.dataSize >= 2) {
            if ((readBigEndian(value.bytes, value.dataSize) & (1u << i)) == 0)
                printf("    Mode         : auto\n");
            else
                printf("    Mode         : forced\n");
        }
    }
}

static int hexValue(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int parseHexValue(const char *text, SMCVal *value)
{
    size_t length = strlen(text);
    size_t i;

    if (length == 0 || length > SMC_DATA_LEN * 2 || (length & 1) != 0)
        return 0;

    for (i = 0; i < length; i += 2) {
        int high = hexValue(text[i]);
        int low = hexValue(text[i + 1]);
        if (high < 0 || low < 0)
            return 0;
        value->bytes[i / 2] = (uint8_t)((high << 4) | low);
    }

    value->dataSize = (uint32_t)(length / 2);
    return 1;
}

static void usage(const char *program)
{
    printf("Apple System Management Control (SMC) Utility %s\n", VERSION);
    printf("Usage:\n");
    printf("%s [options]\n", program);
    printf("    -f         : fan info decoded\n");
    printf("    -h         : help\n");
    printf("    -k <key>   : key to manipulate\n");
    printf("    -l         : list all keys and values\n");
    printf("    -r         : read the value of a key\n");
    printf("    -w <value> : write hexadecimal bytes to a key\n");
    printf("    -v         : version\n\n");
}

int main(int argc, char **argv)
{
    int operation = OP_NONE;
    const char *key = NULL;
    const char *writeText = NULL;
    int i;
    int exitCode = 0;
    SMCVal value;

    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-f") == 0) {
            operation = OP_READ_FAN;
        }
        else if (strcmp(argv[i], "-l") == 0) {
            operation = OP_LIST;
        }
        else if (strcmp(argv[i], "-r") == 0) {
            operation = OP_READ;
        }
        else if (strcmp(argv[i], "-k") == 0 && i + 1 < argc) {
            key = argv[++i];
        }
        else if (strcmp(argv[i], "-w") == 0 && i + 1 < argc) {
            operation = OP_WRITE;
            writeText = argv[++i];
        }
        else if (strcmp(argv[i], "-v") == 0) {
            printf("%s\n", VERSION);
            return 0;
        }
        else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "/?") == 0) {
            usage(argv[0]);
            return 0;
        }
        else {
            usage(argv[0]);
            return 1;
        }
    }

    if (operation == OP_NONE) {
        usage(argv[0]);
        return 1;
    }

    if ((operation == OP_READ || operation == OP_WRITE) &&
        (key == NULL || strlen(key) != SMC_KEY_LEN)) {
        fprintf(stderr, "Error: specify a four-character SMC key with -k.\n");
        return 1;
    }

    memset(&value, 0, sizeof(value));
    if (operation == OP_WRITE) {
        memcpy(value.key, key, SMC_KEY_LEN);
        if (writeText == NULL || !parseHexValue(writeText, &value)) {
            fprintf(stderr, "Error: -w expects an even number of 1-64 hexadecimal digits.\n");
            return 1;
        }
    }

    if (!SMCOpen())
        return 1;

    switch (operation) {
    case OP_LIST:
        SMCPrintAll();
        break;
    case OP_READ:
        if (SMCReadKey(key, &value))
            printVal(&value);
        else {
            fprintf(stderr, "Error: SMCReadKey(%s) failed (Windows error %lu).\n",
                    key, (unsigned long)GetLastError());
            exitCode = 1;
        }
        break;
    case OP_READ_FAN:
        SMCPrintFans();
        break;
    case OP_WRITE:
        if (!SMCWriteKey(&value)) {
            fprintf(stderr, "Error: SMCWriteKey(%s) failed (Windows error %lu).\n",
                    key, (unsigned long)GetLastError());
            exitCode = 1;
        }
        break;
    default:
        break;
    }

    SMCClose();
    return exitCode;
}
