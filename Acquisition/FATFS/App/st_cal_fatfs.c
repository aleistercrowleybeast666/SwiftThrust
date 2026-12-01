#include "st_cal_fatfs.h"
#include <limits.h>
#include <string.h>
static const char *const names[] = {"CAL0.BIN", "CAL1.BIN"};
static bool idle(st_cal_fatfs *s)
{
    return s->logger && s->logger->state == ST_IDLE && !s->logger->inflight &&
           !atomic_load_explicit(&s->logger->capture_enabled, memory_order_acquire) &&
           st_fatfs_idle(s->worker);
}
void st_cal_fatfs_init(st_cal_fatfs *s, st_fatfs_worker *w, st_logger *l, st_cal_binding b)
{
    *s = (st_cal_fatfs){.worker = w, .logger = l, .binding = b};
}
static bool parse(const uint8_t *p, st_cal_profile *out, uint64_t *gen)
{
    if (memcmp(p, "STCS0001", 8) || memcmp(p + 512, "STCC0001", 8) || !st_get64(p + 8) ||
        st_get32(p + 508) != st_crc32(p, 508) || st_get32(p + 1020) != st_crc32(p + 512, 508) ||
        st_get64(p + 8) != st_get64(p + 520) || st_get32(p + 528) != st_get32(p + 508))
        return false;
    for (unsigned i = 16; i < 32; i++)
        if (p[i])
            return false;
    for (unsigned i = 288; i < 508; i++)
        if (p[i])
            return false;
    for (unsigned i = 532; i < 1020; i++)
        if (p[i])
            return false;
    if (!st_cal_profile_decode(out, p + 32, 256))
        return false;
    *gen = st_get64(p + 8);
    return true;
}
/* 0=absent,1=valid,2=damaged,-1=IO. Never expose a partial decode. */
static int read_slot(st_cal_fatfs *s, unsigned slot, st_cal_profile *out, uint64_t *gen)
{
    FIL file;
    UINT got = 0;
    FRESULT r = f_open(&file, names[slot], FA_READ);
    s->last_result = r;
    if (r == FR_NO_FILE)
        return 0;
    if (r != FR_OK)
        return -1;
    bool size = f_size(&file) == 1024;
    if (size)
        r = f_read(&file, s->frame, 1024, &got);
    FRESULT close = f_close(&file);
    if (r != FR_OK || close != FR_OK)
    {
        s->last_result = r != FR_OK ? r : close;
        return -1;
    }
    if (!size || got != 1024 || !parse(s->frame, out, gen))
        return 2;
    return 1;
}
static bool Calibration_MatchesBinding(st_cal_fatfs *s, st_cal_profile *profile)
{
    if (st_cal_binding_equal(profile->binding, s->binding))
        return true;
    if (!s->binding.card_managed || profile->binding.card_managed || !profile->binding.verified)
        return false;
    /* A validated legacy profile may supply the two points if every measurement setting
     * matches. Only the old operator-supplied identity and rating are retired. */
    st_cal_binding migrated = profile->binding;
    migrated.card_managed = true;
    migrated.verified = false;
    migrated.profile_id = s->binding.profile_id;
    migrated.config_id = 0;
    migrated.sensor_id = 0;
    migrated.rated_force_nn = 0;
    if (!st_cal_binding_equal(migrated, s->binding))
        return false;
    profile->binding = migrated;
    return st_cal_profile_encode(profile, s->frame) == ST_CAL_PROFILE_BYTES;
}
st_cal_disk_state st_cal_fatfs_open(st_cal_fatfs *s, st_cal_profile *active)
{
    if (!active || !idle(s))
    {
        s->state = ST_CAL_DISK_BUSY;
        return s->state;
    }
    s->opened = false;
    *active = (st_cal_profile){0};
    st_cal_profile best = {0}, p;
    uint64_t best_gen = 0, gen = 0;
    uint64_t foreign_gen = 0, previous_gen = 0;
    bool damaged = false;
    unsigned best_slot = 0;
    unsigned foreign_slot = 0;
    for (unsigned i = 0; i < 2; i++)
    {
        int r = read_slot(s, i, &p, &gen);
        if (r < 0)
        {
            s->state = ST_CAL_DISK_IO;
            s->fault = true;
            return s->state;
        }
        if (r == 2)
            damaged = true;
        if (r != 1)
            continue;
        if (gen == previous_gen)
        {
            s->state = ST_CAL_DISK_DAMAGED;
            s->fault = true;
            return s->state;
        }
        previous_gen = gen;
        if (!Calibration_MatchesBinding(s, &p))
        {
            if (gen > foreign_gen)
            {
                foreign_gen = gen;
                foreign_slot = i;
            }
            continue;
        }
        if (gen == best_gen)
        {
            s->state = ST_CAL_DISK_DAMAGED;
            s->fault = true;
            return s->state;
        }
        if (gen > best_gen)
        {
            best = p;
            best_gen = gen;
            best_slot = i;
        }
    }
    if (!best_gen && !foreign_gen && damaged)
    {
        s->state = ST_CAL_DISK_DAMAGED;
        s->fault = true;
        return s->state;
    }
    /* A newer incompatible configuration must invalidate even an older matching
     * slot. Only an explicit completed calibration may create the next generation. */
    if (foreign_gen > best_gen)
    {
        s->generation = foreign_gen;
        s->revision = 0;
        s->active_slot = foreign_slot;
        s->opened = true;
        s->fault = false;
        s->state = ST_CAL_DISK_MIGRATION;
        return s->state;
    }
    s->generation = best_gen;
    s->revision = best_gen ? best.revision : 0;
    s->active_slot = best_slot;
    s->opened = true;
    s->fault = false;
    s->state = best_gen ? ST_CAL_DISK_VALID : ST_CAL_DISK_EMPTY;
    if (best_gen)
        *active = best;
    return s->state;
}
static bool save(void *ctx, const uint8_t profile[256])
{
    st_cal_fatfs *s = ctx;
    st_cal_profile p;
    if (!s->opened || s->fault || !idle(s) || s->generation == UINT64_MAX ||
        !st_cal_profile_decode(&p, profile, 256) || !st_cal_binding_equal(p.binding, s->binding) ||
        s->revision == UINT32_MAX || p.revision != s->revision + 1)
        return false;
    unsigned slot = s->generation ? 1u - s->active_slot : 0;
    uint64_t gen = s->generation + 1;
    memset(s->frame, 0, sizeof(s->frame));
    memcpy(s->frame, "STCS0001", 8);
    st_put64(s->frame + 8, gen);
    memcpy(s->frame + 32, profile, 256);
    st_put32(s->frame + 508, st_crc32(s->frame, 508));
    memcpy(s->frame + 512, "STCC0001", 8);
    st_put64(s->frame + 520, gen);
    st_put32(s->frame + 528, st_get32(s->frame + 508));
    st_put32(s->frame + 1020, st_crc32(s->frame + 512, 508));
    FIL file;
    UINT n = 0;
    FRESULT r = f_open(&file, names[slot], FA_WRITE | FA_OPEN_ALWAYS);
    bool opened = r == FR_OK;
    if (opened && f_size(&file) != 0 && f_size(&file) != 1024)
        r = FR_INVALID_OBJECT;
    if (r == FR_OK)
    {
        r = f_write(&file, s->frame, 512, &n);
        if (r == FR_OK && n != 512)
            r = FR_DISK_ERR;
    }
    if (r == FR_OK)
        r = f_sync(&file); /* prepare before commit seal */
    if (r == FR_OK)
    {
        r = f_write(&file, s->frame + 512, 512, &n);
        if (r == FR_OK && n != 512)
            r = FR_DISK_ERR;
    }
    if (r == FR_OK)
        r = f_sync(&file);
    if (opened)
    {
        FRESULT close = f_close(&file);
        if (r == FR_OK)
            r = close;
    }
    /* Do not return true on queued IO, sync alone, close alone, or cached RAM. */
    if (r == FR_OK)
    {
        r = f_open(&file, names[slot], FA_READ);
        opened = r == FR_OK;
        if (opened && f_size(&file) != 1024)
            r = FR_INVALID_OBJECT;
        uint8_t check[512];
        for (unsigned i = 0; i < 2 && r == FR_OK; i++)
        {
            r = f_read(&file, check, 512, &n);
            if (r == FR_OK && (n != 512 || memcmp(check, s->frame + i * 512, 512)))
                r = FR_DISK_ERR;
        }
        if (opened)
        {
            FRESULT close = f_close(&file);
            if (r == FR_OK)
                r = close;
        }
    }
    s->last_result = r;
    if (r != FR_OK)
    {
        s->fault = true;
        s->state = ST_CAL_DISK_IO;
        return false;
    }
    s->generation = gen;
    s->revision = p.revision;
    s->active_slot = slot;
    s->state = ST_CAL_DISK_VALID;
    return true;
}
st_cal_storage st_cal_fatfs_storage(st_cal_fatfs *s)
{
    return (st_cal_storage){s, save};
}

enum { SCALE_RECORD_BYTES = 32, SCALE_CRC_OFFSET = 28 };
static const char *const scale_names[] = {"NOM0.BIN", "NOM1.BIN"};

static st_cal_disk_state Scale_ReadSlot(st_cal_fatfs *s, unsigned slot, uint32_t *generation,
                                        StScaleConfig *config)
{
    FIL file;
    uint8_t data[SCALE_RECORD_BYTES];
    UINT count = 0;
    FRESULT result = f_open(&file, scale_names[slot], FA_READ);
    if (result == FR_NO_FILE)
        return ST_CAL_DISK_EMPTY;
    if (result != FR_OK)
        return ST_CAL_DISK_IO;
    bool sized = f_size(&file) == sizeof data;
    if (sized)
        result = f_read(&file, data, sizeof data, &count);
    FRESULT close = f_close(&file);
    s->last_result = result != FR_OK ? result : close;
    if (s->last_result != FR_OK)
        return ST_CAL_DISK_IO;
    if (!sized || count != sizeof data || memcmp(data, "STNOM001", 8) ||
        st_get32(data + SCALE_CRC_OFFSET) != st_crc32(data, SCALE_CRC_OFFSET) ||
        data[20] > 1u || data[21] || st_get16(data + 22) || st_get32(data + 24) || data[19] > 1u)
        return ST_CAL_DISK_DAMAGED;
    *generation = st_get32(data + 8);
    *config = (StScaleConfig){.range_milli = st_get32(data + 12), .unit = (StRangeUnit)data[18],
                              .nominal = data[19] != 0, .auto_zero = data[20] != 0,
                              .sensitivity_uv_v = (int16_t)st_get16(data + 16)};
    return *generation && ((*generation - 1u) % 2u == slot) && Scale_IsConfigValid(*config)
               ? ST_CAL_DISK_VALID : ST_CAL_DISK_DAMAGED;
}

st_cal_disk_state Scale_LoadCardSettings(st_cal_fatfs *s, StScaleConfig *config)
{
    *config = (StScaleConfig){0};
    s->scale_generation = 0;
    if (!idle(s))
        return ST_CAL_DISK_BUSY;
    st_cal_disk_state state = ST_CAL_DISK_EMPTY;
    for (unsigned slot = 0; slot < 2; ++slot)
    {
        StScaleConfig candidate;
        uint32_t generation;
        st_cal_disk_state read = Scale_ReadSlot(s, slot, &generation, &candidate);
        if (read == ST_CAL_DISK_IO)
            return read;
        if (read == ST_CAL_DISK_VALID && generation > s->scale_generation)
        {
            *config = candidate;
            s->scale_generation = generation;
            state = ST_CAL_DISK_VALID;
        }
        else if (read == ST_CAL_DISK_DAMAGED && !s->scale_generation)
            state = read;
    }
    return state;
}

StScaleSaveResult Scale_SaveCardSettings(st_cal_fatfs *s, StScaleConfig config)
{
    if (!s->opened || s->fault || !idle(s) || s->scale_generation == UINT32_MAX ||
        !Scale_IsConfigValid(config))
        return ST_SCALE_SAVE_ERROR;
    uint32_t generation = s->scale_generation + 1u;
    const char *name = scale_names[(generation - 1u) % 2u];
    uint8_t data[SCALE_RECORD_BYTES] = "STNOM001";
    st_put32(data + 8, generation);
    st_put32(data + 12, config.range_milli);
    st_put16(data + 16, (uint16_t)config.sensitivity_uv_v);
    data[18] = (uint8_t)config.unit;
    data[19] = config.nominal ? 1u : 0u;
    data[20] = config.auto_zero ? 1u : 0u;
    st_put32(data + SCALE_CRC_OFFSET, st_crc32(data, SCALE_CRC_OFFSET));
    FIL file;
    UINT actual = 0;
    FRESULT result = f_open(&file, name, FA_CREATE_ALWAYS | FA_WRITE);
    if (result == FR_OK)
    {
        result = f_write(&file, data, sizeof data, &actual);
        if (result == FR_OK)
            result = actual == sizeof data ? f_sync(&file) : FR_DISK_ERR;
        FRESULT close = f_close(&file);
        if (result == FR_OK)
            result = close;
    }
    if (result == FR_OK)
    {
        StScaleConfig check;
        uint32_t gen;
        if (Scale_ReadSlot(s, (generation - 1u) % 2u, &gen, &check) != ST_CAL_DISK_VALID ||
            gen != generation || check.nominal != config.nominal || check.range_milli != config.range_milli ||
            check.unit != config.unit || check.sensitivity_uv_v != config.sensitivity_uv_v ||
            check.auto_zero != config.auto_zero)
            result = FR_DISK_ERR;
    }
    s->last_result = result;
    if (result != FR_OK)
    {
        s->fault = true;
        return ST_SCALE_SAVE_ERROR;
    }
    s->scale_generation = generation;
    return ST_SCALE_SAVE_OK;
}
