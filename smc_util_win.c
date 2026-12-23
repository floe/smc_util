/*
 * Apple System Management Control (SMC) Utility - Windows implementation
 *
 * Talks to the legacy Intel Mac SMC through its hardware I/O ports:
 *     data port:          0x300
 *     command/status port: 0x304
 *
 * Port access is provided by the external Highrez InpOut package.
 * This is not an Apple Boot Camp device interface.
 *
 * x86 builds load InpOut32.dll; x64 builds load InpOutx64.dll.
 * Put the DLL matching the executable beside it.
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#define VERSION "1"

#define SMC_DATA_PORT 0x300
#define SMC_CMD_PORT  0x304
#define SMC_ERR_PORT  0x31E

#define SMC_STATUS_AWAITING_DATA 0x01
#define SMC_STATUS_IB_CLOSED     0x02
#define SMC_STATUS_BUSY          0x04

#define SMC_READ_CMD             0x10
#define SMC_WRITE_CMD            0x11
#define SMC_GET_KEY_BY_INDEX_CMD 0x12
#define SMC_GET_KEY_TYPE_CMD     0x13

#define SMC_MIN_WAIT_US 8
#define SMC_KEY_LEN 4
#define SMC_DATA_LEN 32
#define SMC_KEY_INFO_LEN 6

#define DATATYPE_FPE2      "fpe2"
#define DATATYPE_UINT8     "ui8 "
#define DATATYPE_UINT16    "ui16"
#define DATATYPE_UINT32    "ui32"
#define DATATYPE_CHARSTAR  "ch8*"

enum {
    OP_NONE,
    OP_LIST,
    OP_READ,
    OP_READ_FAN,
    OP_WRITE
};

#ifdef _WIN64
#define INPOUT_DLL_W       L"InpOutx64.dll"
#define INPOUT_DLL_NAME    "InpOutx64.dll"
#define INPOUT_ARCH_NAME   "x64"
#else
#define INPOUT_DLL_W       L"InpOut32.dll"
#define INPOUT_DLL_NAME    "InpOut32.dll"
#define INPOUT_ARCH_NAME   "x86"
#endif

typedef SHORT (WINAPI *Inp32Function)(SHORT portAddress);
typedef void (WINAPI *Out32Function)(SHORT portAddress, SHORT data);
typedef BOOL (WINAPI *IsInpOutDriverOpenFunction)(void);

typedef struct {
    char key[SMC_KEY_LEN + 1];
    uint32_t dataSize;
    char dataType[SMC_KEY_LEN + 1];
    uint8_t bytes[SMC_DATA_LEN];
} SMCVal;

static HMODULE inpOutModule = NULL;
static Inp32Function inp32 = NULL;
static Out32Function out32 = NULL;
static IsInpOutDriverOpenFunction isInpOutDriverOpen = NULL;
static LARGE_INTEGER performanceFrequency;

static uint8_t portRead(uint16_t port)
{
    return (uint8_t)inp32((SHORT)port);
}

static void portWrite(uint16_t port, uint8_t value)
{
    out32((SHORT)port, (SHORT)value);
}

/* Busy-wait for a short interval using the high-resolution performance
 * counter. SMC handshakes use microsecond-scale delays; Sleep(1) is too coarse. */
static void delayMicroseconds(uint32_t microseconds)
{
    LARGE_INTEGER start;
    LARGE_INTEGER now;
    LONGLONG ticks;

    QueryPerformanceCounter(&start);
    ticks = (performanceFrequency.QuadPart * (LONGLONG)microseconds + 999999) / 1000000;

    do {
        QueryPerformanceCounter(&now);
        YieldProcessor();
    } while (now.QuadPart - start.QuadPart < ticks);
}

/* Wait until (status & mask) == value. The argument order mirrors the
 * Linux applesmc driver's wait_status(value, mask). */
static int waitStatus(uint8_t value, uint8_t mask)
{
    uint32_t delayUs = SMC_MIN_WAIT_US;
    int i;

    for (i = 0; i < 24; ++i) {
        uint8_t status = portRead(SMC_CMD_PORT);

        if ((status & mask) == value)
            return 1;

        delayMicroseconds(delayUs);
        if (i > 9)
            delayUs <<= 1;
    }

    SetLastError(ERROR_TIMEOUT);
    return 0;
}

static int sendCommand(uint8_t command)
{
    if (!waitStatus(0, SMC_STATUS_IB_CLOSED))
        return 0;

    portWrite(SMC_CMD_PORT, command);
    return 1;
}

static int sendByte(uint8_t value, uint16_t port)
{
    /* Wait for the input buffer to open, then for the controller's busy
     * handshake before placing the next byte on the data port. */
    if (!waitStatus(0, SMC_STATUS_IB_CLOSED))
        return 0;
    if (!waitStatus(SMC_STATUS_BUSY, SMC_STATUS_BUSY))
        return 0;

    portWrite(port, value);
    return 1;
}

static int smcIsSane(void)
{
    /* A stuck BUSY bit can sometimes be cleared by issuing a READ command. */
    if (waitStatus(0, SMC_STATUS_BUSY))
        return 1;

    if (!sendCommand(SMC_READ_CMD))
        return 0;

    return waitStatus(0, SMC_STATUS_BUSY);
}

static int sendArgument(const uint8_t key[SMC_KEY_LEN])
{
    int i;

    for (i = 0; i < SMC_KEY_LEN; ++i) {
        if (!sendByte(key[i], SMC_DATA_PORT))
            return 0;
    }

    return 1;
}

/* Low-level SMC transaction. The four-byte argument is either an ASCII key
 * (for example "FNum") or a big-endian key index for command 0x12. */
static int readSMC(uint8_t command,
                   const uint8_t argument[SMC_KEY_LEN],
                   uint8_t *buffer,
                   uint8_t length)
{
    int i;

    if (length > SMC_DATA_LEN || (length != 0 && buffer == NULL)) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }

    if (!smcIsSane())
        return 0;

    if (!sendCommand(command) || !sendArgument(argument))
        return 0;

    /* Older SMCs expect the requested data length. */
    if (!sendByte(length, SMC_DATA_PORT))
        return 0;

    for (i = 0; i < length; ++i) {
        if (!waitStatus(SMC_STATUS_AWAITING_DATA | SMC_STATUS_BUSY,
                        SMC_STATUS_AWAITING_DATA | SMC_STATUS_BUSY))
            return 0;

        buffer[i] = portRead(SMC_DATA_PORT);
    }

    /* Drain any residual bytes, as the Linux driver does, then wait for the
     * controller to leave BUSY state before the next transaction. */
    for (i = 0; i < 16; ++i) {
        uint8_t status;

        delayMicroseconds(SMC_MIN_WAIT_US);
        status = portRead(SMC_CMD_PORT);
        if ((status & SMC_STATUS_AWAITING_DATA) == 0)
            break;

        (void)portRead(SMC_DATA_PORT);
    }

    return waitStatus(0, SMC_STATUS_BUSY);
}

static int writeSMC(uint8_t command,
                    const uint8_t argument[SMC_KEY_LEN],
                    const uint8_t *buffer,
                    uint8_t length)
{
    int i;

    if (length > SMC_DATA_LEN || (length != 0 && buffer == NULL)) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }

    if (!smcIsSane())
        return 0;

    if (!sendCommand(command) || !sendArgument(argument))
        return 0;

    if (!sendByte(length, SMC_DATA_PORT))
        return 0;

    for (i = 0; i < length; ++i) {
        if (!sendByte(buffer[i], SMC_DATA_PORT))
            return 0;
    }

    return waitStatus(0, SMC_STATUS_BUSY);
}

static int SMCOpen(void)
{
    inpOutModule = LoadLibraryW(INPOUT_DLL_W);
    if (inpOutModule == NULL) {
        DWORD error = GetLastError();
        fprintf(stderr,
                "Error: could not load %s (Windows error %lu).\n"
                "This is the DLL required by the %s executable.\n"
                "Place %s beside this executable.\n",
                INPOUT_DLL_NAME, (unsigned long)error,
                INPOUT_ARCH_NAME, INPOUT_DLL_NAME);
        return 0;
    }

    inp32 = (Inp32Function)GetProcAddress(inpOutModule, "Inp32");
    out32 = (Out32Function)GetProcAddress(inpOutModule, "Out32");
    isInpOutDriverOpen = (IsInpOutDriverOpenFunction)
        GetProcAddress(inpOutModule, "IsInpOutDriverOpen");

    if (inp32 == NULL || out32 == NULL || isInpOutDriverOpen == NULL) {
        fprintf(stderr,
                "Error: %s is missing one or more required exports.\n"
                "Use the matching %s DLL from the Highrez InpOut package.\n",
                INPOUT_DLL_NAME, INPOUT_ARCH_NAME);
        SetLastError(ERROR_PROC_NOT_FOUND);
        FreeLibrary(inpOutModule);
        inpOutModule = NULL;
        return 0;
    }

    /* InpOut installs its embedded kernel driver when the DLL is first loaded.
     * That first run requires an elevated command prompt. */
    if (!isInpOutDriverOpen()) {
        fprintf(stderr,
                "Error: the InpOut driver required by %s did not open.\n"
                "Run this utility from an Administrator command prompt once\n"
                "so InpOut can install/start its driver, then try again.\n",
                INPOUT_DLL_NAME);
        SetLastError(ERROR_ACCESS_DENIED);
        FreeLibrary(inpOutModule);
        inpOutModule = NULL;
        inp32 = NULL;
        out32 = NULL;
        isInpOutDriverOpen = NULL;
        return 0;
    }

    if (!QueryPerformanceFrequency(&performanceFrequency) ||
        performanceFrequency.QuadPart <= 0) {
        fprintf(stderr, "Error: high-resolution performance counter unavailable.\n");
        SetLastError(ERROR_NOT_SUPPORTED);
        FreeLibrary(inpOutModule);
        inpOutModule = NULL;
        inp32 = NULL;
        out32 = NULL;
        isInpOutDriverOpen = NULL;
        return 0;
    }

    return 1;
}

static void SMCClose(void)
{
    if (inpOutModule != NULL)
        FreeLibrary(inpOutModule);

    inpOutModule = NULL;
    inp32 = NULL;
    out32 = NULL;
    isInpOutDriverOpen = NULL;
}

static int SMCReadKeyInfo(const char key[SMC_KEY_LEN], uint8_t *dataSize,
                          char dataType[SMC_KEY_LEN + 1], uint8_t *attributes)
{
    uint8_t info[SMC_KEY_INFO_LEN] = { 0 };

    if (!readSMC(SMC_GET_KEY_TYPE_CMD, (const uint8_t *)key,
                 info, (uint8_t)sizeof(info)))
        return 0;

    if (info[0] > SMC_DATA_LEN) {
        SetLastError(ERROR_INVALID_DATA);
        return 0;
    }

    *dataSize = info[0];
    memcpy(dataType, &info[1], SMC_KEY_LEN);
    dataType[SMC_KEY_LEN] = '\0';
    if (attributes != NULL)
        *attributes = info[5];

    return 1;
}

static int SMCReadKey(const char *key, SMCVal *value)
{
    uint8_t dataSize = 0;
    uint8_t attributes = 0;

    if (strlen(key) != SMC_KEY_LEN) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }

    memset(value, 0, sizeof(*value));
    memcpy(value->key, key, SMC_KEY_LEN);

    if (!SMCReadKeyInfo(key, &dataSize, value->dataType, &attributes))
        return 0;

    (void)attributes;
    value->dataSize = dataSize;
    if (dataSize == 0)
        return 1;

    if (!readSMC(SMC_READ_CMD, (const uint8_t *)key,
                 value->bytes, dataSize))
        return 0;

    return 1;
}

static int SMCWriteKey(const SMCVal *value)
{
    uint8_t expectedSize = 0;
    uint8_t attributes = 0;
    char dataType[SMC_KEY_LEN + 1];

    if (strlen(value->key) != SMC_KEY_LEN ||
        value->dataSize == 0 || value->dataSize > SMC_DATA_LEN) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }

    if (!SMCReadKeyInfo(value->key, &expectedSize, dataType, &attributes))
        return 0;

    (void)attributes;
    if (expectedSize != value->dataSize) {
        fprintf(stderr, "Error: key %s expects %u byte(s), got %lu.\n",
                value->key, (unsigned int)expectedSize,
                (unsigned long)value->dataSize);
        SetLastError(ERROR_INVALID_DATA);
        return 0;
    }

    return writeSMC(SMC_WRITE_CMD, (const uint8_t *)value->key,
                    value->bytes, (uint8_t)value->dataSize);
}

static int SMCReadKeyByIndex(uint32_t index, char key[SMC_KEY_LEN + 1])
{
    uint8_t indexBytes[SMC_KEY_LEN];
    uint8_t rawKey[SMC_KEY_LEN];

    indexBytes[0] = (uint8_t)((index >> 24) & 0xff);
    indexBytes[1] = (uint8_t)((index >> 16) & 0xff);
    indexBytes[2] = (uint8_t)((index >> 8) & 0xff);
    indexBytes[3] = (uint8_t)(index & 0xff);

    if (!readSMC(SMC_GET_KEY_BY_INDEX_CMD, indexBytes, rawKey,
                 (uint8_t)sizeof(rawKey)))
        return 0;

    memcpy(key, rawKey, SMC_KEY_LEN);
    key[SMC_KEY_LEN] = '\0';
    return 1;
}

static uint32_t SMCReadIndexCount(void)
{
    SMCVal value;

    if (!SMCReadKey("#KEY", &value)) {
        fprintf(stderr, "Error: could not read #KEY.\n");
        return 0;
    }

    if (value.dataSize != 4) {
        fprintf(stderr, "Error: #KEY returned %lu bytes; expected 4.\n",
                (unsigned long)value.dataSize);
        SetLastError(ERROR_INVALID_DATA);
        return 0;
    }

    {
        uint32_t count = (uint32_t)(((uint32_t)value.bytes[0] << 24) |
                                    ((uint32_t)value.bytes[1] << 16) |
                                    ((uint32_t)value.bytes[2] << 8) |
                                    (uint32_t)value.bytes[3]);
        if (count > 65536u) {
            fprintf(stderr, "Error: SMC reported an implausible key count (%lu).\n",
                    (unsigned long)count);
            SetLastError(ERROR_INVALID_DATA);
            return 0;
        }
        return count;
    }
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
    if (totalFans > 32u) {
        fprintf(stderr, "Error: SMC reported an implausible fan count (%lu).\n",
                (unsigned long)totalFans);
        return;
    }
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
            DWORD error = GetLastError();
            uint8_t status = portRead(SMC_CMD_PORT);
            uint8_t result = portRead(SMC_ERR_PORT);
            fprintf(stderr, "Error: SMCReadKey(%s) failed (Windows error %lu, status %02x, SMC result %02x).\n",
                    key, (unsigned long)error, status, result);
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
