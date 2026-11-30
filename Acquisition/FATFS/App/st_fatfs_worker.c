#include "st_fatfs_worker.h"
#include <stdio.h>
#include <string.h>
enum
{
    FILE_FREE,
    FILE_QUEUED,
    FILE_RUNNING,
    FILE_DONE,
    FILE_ERROR
};
enum
{
    FATFS_STLOG_HEADER_BYTES = 512,
    FATFS_STLOG_RECORD_BYTES = 32,
    FATFS_STLOG_TIME_OFFSET = 4,
    FATFS_STLOG_RAW_OFFSET = 12,
    FATFS_STLOG_FLAGS_OFFSET = 22,
    FATFS_BINARY_LAST_INDEX = 9999999,
    FATFS_TRF_LAST_INDEX = 999999,
    FATFS_TRF_LINE_BYTES = 32,
    FATFS_US_PER_SECOND = 1000000
};
void st_fatfs_init(st_fatfs_worker *w, bool verified)
{
    memset(w, 0, sizeof(*w));
    atomic_init(&w->state, FILE_FREE);
    w->verified = verified;
}
void FatFsWorker_InitTrf(st_fatfs_worker *w, bool verified)
{
    st_fatfs_init(w, verified);
    w->trf_enabled = true;
}
static st_async_result submit(void *ctx, st_file_op op, const uint8_t *p, size_t n)
{
    st_fatfs_worker *w = ctx;
    if (!w->verified || n > ST_STAGE_BYTES || (n && !p))
        return ST_IO_ERROR;
    if (atomic_load_explicit(&w->state, memory_order_acquire) != FILE_FREE)
        return ST_IO_WAIT;
    w->op = op;
    w->data = p;
    w->length = n;
    w->completed = 0;
    atomic_store_explicit(&w->state, FILE_QUEUED, memory_order_release);
    return ST_IO_DONE;
}
static st_async_result poll(void *ctx, size_t *bytes)
{
    st_fatfs_worker *w = ctx;
    unsigned state = atomic_load_explicit(&w->state, memory_order_acquire);
    if (state == FILE_ERROR)
        return ST_IO_ERROR;
    if (state != FILE_DONE)
        return ST_IO_WAIT;
    *bytes = w->completed;
    atomic_store_explicit(&w->state, FILE_FREE, memory_order_release);
    return ST_IO_DONE;
}
st_file_port st_fatfs_port(st_fatfs_worker *w)
{
    return (st_file_port){w, submit, poll};
}
static void FatFsWorker_LogName(const st_fatfs_worker *w, uint32_t index,
                               char name[FATFS_LOG_NAME_BYTES])
{
    (void)snprintf(name, FATFS_LOG_NAME_BYTES, w->trf_enabled ? "DATA_%06lu.TXT" : "S%07lu.BIN",
                   (unsigned long)index);
}
static int FatFsWorker_FormatTrfLine(char *line, size_t capacity, uint64_t elapsed_us, int32_t raw)
{
    uint64_t seconds = elapsed_us / FATFS_US_PER_SECOND;
    if (seconds > UINT32_MAX)
        return -1;
    return snprintf(line, capacity, "%lu.%06lu,%ld\r\n", (unsigned long)seconds,
                    (unsigned long)(elapsed_us % FATFS_US_PER_SECOND), (long)raw);
}
static FRESULT FatFsWorker_WriteTrf(st_fatfs_worker *w)
{
    FatFsTrfState next = w->trf;
    if (!next.header_seen)
    {
        if (w->length != FATFS_STLOG_HEADER_BYTES || memcmp(w->data, "STLOG001", 8))
            return FR_INVALID_PARAMETER;
        w->trf.header_seen = true;
        w->completed = w->length;
        return FR_OK;
    }
    if (!w->length || w->length % FATFS_STLOG_RECORD_BYTES || next.end_seen)
        return FR_INVALID_PARAMETER;

    size_t used = 0;
    for (size_t offset = 0; offset < w->length; offset += FATFS_STLOG_RECORD_BYTES)
    {
        const uint8_t *record = w->data + offset;
        uint16_t flags = st_get16(record + FATFS_STLOG_FLAGS_OFFSET);
        if (flags & ST_REC_END)
        {
            if (flags != ST_REC_END || offset + FATFS_STLOG_RECORD_BYTES != w->length)
                return FR_INVALID_PARAMETER;
            next.end_seen = true;
            break;
        }
        uint64_t time_us = st_get64(record + FATFS_STLOG_TIME_OFFSET);
        if ((flags & (ST_REC_CRC | ST_REC_FORMAT | ST_REC_ADC_FAULT | ST_REC_SATURATED | ST_REC_TIME)) ||
            (next.samples && time_us <= next.last_us))
        {
            if (next.skipped != UINT32_MAX)
                next.skipped++;
            continue;
        }
        int32_t raw = (int32_t)st_get32(record + FATFS_STLOG_RAW_OFFSET);
        if (!next.samples)
        {
            next.first_us = time_us;
            next.first_raw = raw;
        }
        size_t capacity = sizeof w->trf_buffer - used;
        int count = FatFsWorker_FormatTrfLine(w->trf_buffer + used, capacity,
                                             time_us - next.first_us, raw);
        if (count < 0 || (size_t)count >= capacity)
            return FR_INVALID_PARAMETER;
        used += (size_t)count;
        next.samples++;
        next.last_us = time_us;
        next.last_raw = raw;
    }
    if (used)
    {
        UINT written = 0;
        FRESULT result = f_write(&w->file, w->trf_buffer, (UINT)used, &written);
        if (result != FR_OK)
            return result;
        if (written != used)
            return FR_DISK_ERR;
    }
    next.bytes = f_tell(&w->file);
    w->trf = next;
    w->completed = w->length;
    return FR_OK;
}
void st_fatfs_worker_step(st_fatfs_worker *w)
{
    if (atomic_load_explicit(&w->state, memory_order_acquire) != FILE_QUEUED)
        return;
    atomic_store_explicit(&w->state, FILE_RUNNING, memory_order_release);
    FRESULT result = FR_INVALID_OBJECT;
    uint32_t last_index = w->trf_enabled ? FATFS_TRF_LAST_INDEX : FATFS_BINARY_LAST_INDEX;
    if (w->op == ST_FILE_OPEN_NEW && !w->opened && w->name_index <= last_index)
    {
        char name[FATFS_LOG_NAME_BYTES];
        FatFsWorker_LogName(w, w->name_index++, name);
        result = f_open(&w->file, name, FA_WRITE | FA_CREATE_NEW);
        if (result == FR_EXIST && w->name_index <= last_index)
        {
            /* One collision per task iteration; never truncate or busy-loop. */
            atomic_store_explicit(&w->state, FILE_QUEUED, memory_order_release);
            return;
        }
        if (result == FR_OK)
        {
            w->trf = (FatFsTrfState){0};
            w->opened = true;
        }
    }
    else if (w->opened)
    {
        if (w->op == ST_FILE_WRITE && w->trf_enabled)
            result = FatFsWorker_WriteTrf(w);
        else if (w->op == ST_FILE_WRITE)
        {
            UINT actual = 0;
            result = f_write(&w->file, w->data, (UINT)w->length, &actual);
            w->completed = actual;
            if (result == FR_OK && actual != w->length)
                result = FR_DISK_ERR;
        }
        else if (w->op == ST_FILE_SYNC)
            result = f_sync(&w->file);
        else if (w->op == ST_FILE_CLOSE && (!w->trf_enabled || w->trf.end_seen))
        {
            result = f_close(&w->file);
            if (result == FR_OK)
                w->opened = false;
        }
    }
    w->last_result = result;
    atomic_store_explicit(&w->state, result == FR_OK ? FILE_DONE : FILE_ERROR,
                          memory_order_release);
}

bool st_fatfs_idle(const st_fatfs_worker *w)
{
    return w && w->verified && !w->opened &&
           atomic_load_explicit(&w->state, memory_order_acquire) == FILE_FREE;
}

static bool FatFsWorker_CheckTrfLine(FIL *file, FSIZE_t file_bytes, bool last,
                                    uint64_t elapsed_us, int32_t raw)
{
    char expected[FATFS_TRF_LINE_BYTES], actual[FATFS_TRF_LINE_BYTES];
    int length = FatFsWorker_FormatTrfLine(expected, sizeof expected, elapsed_us, raw);
    if (length <= 0 || (size_t)length >= sizeof expected || (FSIZE_t)length > file_bytes)
        return false;
    if (last && f_lseek(file, file_bytes - (FSIZE_t)length) != FR_OK)
        return false;
    UINT read = 0;
    return f_read(file, actual, (UINT)length, &read) == FR_OK && read == (UINT)length &&
           !memcmp(expected, actual, (size_t)length);
}

FatFsTrfCheckResult FatFsWorker_CheckTrfLog(const st_fatfs_worker *w, FatFsTrfLogSummary *summary)
{
    if (!summary || !st_fatfs_idle(w) || !w->trf_enabled || !w->name_index || !w->trf.end_seen)
        return FATFS_TRF_CHECK_UNAVAILABLE;
    *summary = (FatFsTrfLogSummary){.bytes = w->trf.bytes, .samples = w->trf.samples,
                                  .skipped = w->trf.skipped, .first_raw = w->trf.first_raw};
    FatFsWorker_LogName(w, w->name_index - 1u, summary->name);
    FIL file;
    if (f_open(&file, summary->name, FA_READ) != FR_OK)
        return FATFS_TRF_CHECK_ERROR;
    bool matches = f_size(&file) == summary->bytes;
    if (matches && summary->samples)
        matches = FatFsWorker_CheckTrfLine(&file, summary->bytes, false, 0, summary->first_raw) &&
                  FatFsWorker_CheckTrfLine(&file, summary->bytes, true,
                                          w->trf.last_us - w->trf.first_us, w->trf.last_raw);
    FRESULT close = f_close(&file);
    return matches && close == FR_OK ? FATFS_TRF_CHECK_OK : FATFS_TRF_CHECK_ERROR;
}
