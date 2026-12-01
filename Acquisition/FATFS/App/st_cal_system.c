#include "st_cal_system.h"
static uint64_t now(void *ctx)
{
    st_cal_system *s = ctx;
    return s->clock_us(s->clock_ctx);
}
static bool idle(void *ctx)
{
    st_cal_system *s = ctx;
    st_logger *l = s->disk.logger;
    return l && l->state == ST_IDLE && !l->inflight && !atomic_load(&l->capture_enabled) &&
           st_fatfs_idle(s->disk.worker);
}
static bool Scale_SaveSettings(void *ctx, StScaleConfig config)
{
    st_cal_system *s = ctx;
    StScaleSaveResult result = Scale_SaveCardSettings(&s->disk, config);
    if (s->disk.fault)
        s->service.setup_error = ST_CAL_STORAGE_ERROR;
    return result == ST_SCALE_SAVE_OK;
}
st_cal_disk_state st_cal_system_init(st_cal_system *s, st_logger *l, st_fatfs_worker *w,
                                     st2_server *server, st_cal_binding binding,
                                     st_cal_policy policy, void *ctx, uint64_t (*clock)(void *))
{
    *s = (st_cal_system){.binding = binding, .clock_ctx = ctx, .clock_us = clock};
    st_cal_fatfs_init(&s->disk, w, l, binding);
    st_cal_disk_state state = st_cal_fatfs_open(&s->disk, &s->active);
    st_cal_storage storage = {0};
    if (state == ST_CAL_DISK_EMPTY || state == ST_CAL_DISK_VALID || state == ST_CAL_DISK_MIGRATION)
        storage = st_cal_fatfs_storage(&s->disk);
    st_cal_service_init(&s->service, &s->active, &s->binding, policy, storage, s,
                        clock ? now : NULL, idle);
    if (binding.card_managed && storage.save)
    {
        st_cal_disk_state settings = Scale_LoadCardSettings(&s->disk, &s->service.scale);
        if (settings == ST_CAL_DISK_EMPTY)
            s->service.scale.auto_zero = ST_AUTO_ZERO_DEFAULT != 0;
        if (settings == ST_CAL_DISK_EMPTY || settings == ST_CAL_DISK_VALID)
            s->service.save_scale = Scale_SaveSettings;
        else
        {
            s->service.setup_error = ST_CAL_STORAGE_ERROR;
            state = settings;
        }
    }
    st_cal_endpoint_init(&s->endpoint, &s->service, l);
    if (server)
        st2_server_attach_calibration(server, st_cal_endpoint_port(&s->endpoint));
    if (l && !s->service.scale.nominal && !s->service.setup_error)
        (void)st_cal_apply_logger(&s->active, s->binding, l);
    else if (l)
        l->config.calibration_valid = false;
    return state;
}
