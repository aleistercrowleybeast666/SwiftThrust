#ifndef ST_FATFS_WORKER_H
#define ST_FATFS_WORKER_H
#include "st_core.h"
#include "ff.h"
enum
{
    FATFS_LOG_NAME_BYTES = 16,
    FATFS_CSV_LINE_BYTES = 48
};
typedef struct
{
    char name[FATFS_LOG_NAME_BYTES];
    FSIZE_t bytes;
    uint32_t samples, skipped;
    int32_t first_raw;
} FatFsCsvLogSummary;
typedef enum
{
    FATFS_CSV_CHECK_OK,
    FATFS_CSV_CHECK_UNAVAILABLE,
    FATFS_CSV_CHECK_ERROR
} FatFsCsvCheckResult;
typedef struct
{
    uint64_t first_us, last_us;
    FSIZE_t bytes;
    uint32_t samples, skipped;
    int32_t first_raw, last_raw;
    int32_t zero_raw;
    int64_t slope_nn;
    bool header_seen, end_seen;
} FatFsCsvState;
typedef struct
{
    FIL file;
    _Atomic(unsigned) state;
    st_file_op op;
    const uint8_t *data;
    size_t length, completed;
    uint32_t name_index;
    bool verified, opened;
    FRESULT last_result;
    bool csv_enabled;
    FatFsCsvState csv;
    char csv_buffer[(ST_STAGE_BYTES / 32u) * FATFS_CSV_LINE_BYTES + 1u];
} st_fatfs_worker;
/* A mounted, exclusively owned volume is required. Run the blocking worker
 * in a lower-priority task, or a single owner whose block-device wait yields
 * service the logger without reentering this worker/FatFs (ReferenceApp). */
void st_fatfs_init(st_fatfs_worker *, bool mounted_and_verified);
/* Consume the logger's records and write SI force CSV in the same volume owner. */
void FatFsWorker_InitCsv(st_fatfs_worker *, bool mounted_and_verified);
st_file_port st_fatfs_port(st_fatfs_worker *);
void st_fatfs_worker_step(st_fatfs_worker *);
/* Called by the same volume owner, not a cross-task lock. */
bool st_fatfs_idle(const st_fatfs_worker *);
FatFsCsvCheckResult FatFsWorker_CheckCsvLog(const st_fatfs_worker *, FatFsCsvLogSummary *);
#endif
