#include "st_cal_ui.h"
#include "st_ui.h"
#include <stdio.h>
#include <string.h>
static const st_cal_reference presets[] = {
    {ST_CAL_GRAMS, 100000, ST_CAL_G0_UM_S2},   {ST_CAL_GRAMS, 200000, ST_CAL_G0_UM_S2},
    {ST_CAL_GRAMS, 500000, ST_CAL_G0_UM_S2},   {ST_CAL_KILOGRAMS, 1000, ST_CAL_G0_UM_S2},
    {ST_CAL_KILOGRAMS, 2000, ST_CAL_G0_UM_S2}, {ST_CAL_KILOGRAMS, 5000, ST_CAL_G0_UM_S2},
    {ST_CAL_KILOGRAMS, 10000, ST_CAL_G0_UM_S2}};
enum
{
    PRESET_COUNT = sizeof(presets) / sizeof(presets[0]),
    DIGITS = 9,
    GRAVITY_DIGITS = 8, /* Two integer and six fractional digits in m/s2. */
    EDITOR_BACK = DIGITS + 1
};
static const uint32_t place_value[] = {100000000, 10000000, 1000000, 100000, 10000,
                                       1000,      100,      10,      1};
enum
{
    REFERENCE_BACK,
    REFERENCE_USE,
    REFERENCE_GRAVITY
};
static void coefficient_text(char out[22], int64_t value)
{
    char reverse[20];
    unsigned count = 0, at = 0;
    uint64_t magnitude = value < 0 ? (uint64_t)(-(value + 1)) + 1u : (uint64_t)value;
    do
    {
        reverse[count++] = (char)('0' + magnitude % 10u);
        magnitude /= 10u;
    } while (magnitude);
    if (value < 0)
        out[at++] = '-';
    while (count)
        out[at++] = reverse[--count];
    out[at] = 0;
}
static const char *unit_name(st_cal_unit unit)
{
    return unit == ST_CAL_GRAMS ? "g" : (unit == ST_CAL_KILOGRAMS ? "kg" : "N");
}
static const char *Calibration_GetErrorText(st_cal_error error)
{
    switch (error)
    {
    case ST_CAL_CONFIG: return Ui_Text("配置无效", "INVALID CONFIG");
    case ST_CAL_BUSY: return Ui_Text("采集端未空闲", "ACQ NOT IDLE");
    case ST_CAL_REFERENCE: return Ui_Text("参考值超出范围", "REFERENCE RANGE");
    case ST_CAL_ADC: return Ui_Text("ADC数据无效或饱和", "ADC INVALID / CLIPPED");
    case ST_CAL_SEQUENCE: return Ui_Text("采样中断或缺样", "SAMPLE DISCONTINUITY");
    case ST_CAL_CLOCK: return Ui_Text("采样时钟异常", "CLOCK ERROR");
    case ST_CAL_TIMEOUT: return Ui_Text("采样超时", "SAMPLE TIMEOUT");
    case ST_CAL_UNSTABLE: return Ui_Text("载荷波动过大", "LOAD UNSTABLE");
    case ST_CAL_SPAN: return Ui_Text("加载变化过小", "LOAD CHANGE TOO SMALL");
    case ST_CAL_CONFLICT: return Ui_Text("标定记录冲突", "CAL RECORD CONFLICT");
    case ST_CAL_STORAGE_UNBOUND: return Ui_Text("标定存储不可用", "STORAGE UNAVAILABLE");
    case ST_CAL_STORAGE_ERROR: return Ui_Text("TF卡读写失败", "TF READ/WRITE ERROR");
    case ST_CAL_ZERO_EXPIRED: return Ui_Text("空载零点已过期", "ZERO EXPIRED");
    case ST_CAL_COEFFICIENT: return Ui_Text("标定系数过小", "COEFF TOO SMALL");
    case ST_CAL_LINK: return Ui_Text("标定通信未确认", "CAL LINK UNCONFIRMED");
    case ST_CAL_CONFIG_FILE_MISSING: return Ui_Text("请更新采集端", "UPDATE ACQ FIRMWARE");
    case ST_CAL_TF_MOUNT_FAILED: return Ui_Text("TF卡挂载失败", "TF MOUNT FAILED");
    case ST_CAL_TF_ABSENT: return Ui_Text("未插TF卡", "NO TF CARD");
    default: return Ui_Text("标定请求被拒绝", "CAL REQUEST REJECTED");
    }
}
static void value_text(char *out, size_t size, st_cal_reference ref, bool fixed)
{
    if (fixed)
        (void)snprintf(out, size, "%06lu.%03lu %s", (unsigned long)(ref.milli_units / 1000),
                       (unsigned long)(ref.milli_units % 1000), unit_name(ref.unit));
    else
        (void)snprintf(out, size, "%lu.%03lu %s", (unsigned long)(ref.milli_units / 1000),
                       (unsigned long)(ref.milli_units % 1000), unit_name(ref.unit));
}
static void page(st_cal_ui *u, st_cal_ui_page next, unsigned selected)
{
    u->page = next;
    u->selection = selected;
    u->editing = false;
    u->local_error = false;
}
static void refresh(st_cal_ui *u)
{
    if (!u->port.snapshot || !u->port.snapshot(u->port.ctx, &u->view))
    {
        u->view = (st_cal_view){.error = ST_CAL_CONFIG};
        return;
    }
    if (u->page >= ST_CAL_UI_SCALE)
    {
        if (!u->scale_loaded && u->view.scale_supported && !u->view.uncertain && !u->view.pending)
        {
            u->scale_draft = u->view.scale;
            u->scale_loaded = true;
        }
        return;
    }
    if (!u->view.pending &&
        (u->view.state == ST_CAL_FAILED || u->view.state == ST_CAL_CANCELLED ||
         u->view.request_failed) &&
        u->page != ST_CAL_UI_INTRO)
        page(u, ST_CAL_UI_RESULT, 0);
    else if (!u->view.pending && u->page == ST_CAL_UI_WAIT_ZERO &&
             u->view.state == ST_CAL_LOAD_READY)
        page(u, ST_CAL_UI_LOAD_KIND, 2);
    else if (!u->view.pending && u->page == ST_CAL_UI_WAIT_LOAD && u->view.state == ST_CAL_REVIEW)
        page(u, ST_CAL_UI_REVIEW, 1);
}
void st_cal_ui_init(st_cal_ui *u, st_cal_control_port port)
{
    *u = (st_cal_ui){.port = port};
    st_cal_ui_open(u);
}
void st_cal_ui_open(st_cal_ui *u)
{
    page(u, ST_CAL_UI_INTRO, 1);
    u->draft = (st_cal_reference){0};
    u->edit_value = 0;
    u->unit_reset = false;
    refresh(u);
}
StScaleRequestResult Calibration_OpenScaleSettings(st_cal_ui *u)
{
    if (!u->port.scale_config || u->port.scale_config(u->port.ctx, NULL) != ST_SCALE_REQUEST_OK)
        return ST_SCALE_REQUEST_REJECTED;
    u->scale_loaded = false;
    page(u, ST_CAL_UI_SCALE, 0);
    refresh(u);
    return ST_SCALE_REQUEST_OK;
}
enum { SCALE_BACK, SCALE_METHOD, SCALE_UNIT, SCALE_RANGE, SCALE_SENS, SCALE_SIGN, SCALE_SAVE,
       SCALE_OPTIONS, SCALE_SENS_DIGITS = 4 };
static const char *const scale_units[] = {"N", "kN", "kgf", "gf"};
static bool Scale_HandleMenu(st_cal_ui *u, st_cal_ui_event event, bool idle)
{
    if (u->view.pending)
        return event == ST_CAL_UI_BACK;
    if (u->page == ST_CAL_UI_SCALE_SAVING)
        return event == ST_CAL_UI_BACK || event == ST_CAL_UI_PRESS;
    if (!u->scale_loaded || u->view.uncertain || !u->view.configured || !u->view.scale_supported)
        return event == ST_CAL_UI_BACK || event == ST_CAL_UI_PRESS;
    bool menu = u->page == ST_CAL_UI_SCALE;
    bool range = u->page == ST_CAL_UI_SCALE_RANGE;
    unsigned digits = range ? DIGITS : SCALE_SENS_DIGITS;
    unsigned count = menu ? SCALE_OPTIONS : digits + 2u;
    if (event == ST_CAL_UI_BACK || (event == ST_CAL_UI_PRESS && !u->editing &&
                                     u->selection == (menu ? SCALE_BACK : digits + 1u)))
    {
        if (menu)
            return true;
        if (u->editing)
        {
            u->edit_value = u->edit_backup;
            u->editing = false;
        }
        else
            page(u, ST_CAL_UI_SCALE, range ? SCALE_RANGE : SCALE_SENS);
        return false;
    }
    if (event == ST_CAL_UI_NEXT || event == ST_CAL_UI_PREV)
    {
        if (u->editing)
        {
            uint32_t place = place_value[DIGITS - digits + u->selection];
            uint32_t digit = u->edit_value / place % 10u;
            uint32_t next = (digit + (event == ST_CAL_UI_NEXT ? 1u : 9u)) % 10u;
            u->edit_value = u->edit_value - digit * place + next * place;
        }
        else
            u->selection = (u->selection + (event == ST_CAL_UI_NEXT ? 1u : count - 1u)) % count;
        u->local_error = ST_CAL_OK;
        return false;
    }
    if (event != ST_CAL_UI_PRESS)
        return false;
    StScaleConfig *draft = &u->scale_draft;
    if (!menu)
    {
        if (u->selection < digits)
        {
            if (!u->editing)
                u->edit_backup = u->edit_value;
            u->editing = !u->editing;
        }
        else if (u->edit_value)
        {
            if (range)
                draft->range_milli = u->edit_value;
            else
                draft->sensitivity_uv_v = (int16_t)((int)u->edit_value *
                                                     (draft->sensitivity_uv_v < 0 ? -1 : 1));
            page(u, ST_CAL_UI_SCALE, range ? SCALE_RANGE : SCALE_SENS);
        }
        else
            u->local_error = ST_CAL_REFERENCE;
        return false;
    }
    switch (u->selection)
    {
    case SCALE_METHOD: draft->nominal = !draft->nominal; break;
    case SCALE_UNIT:
        draft->unit = (StRangeUnit)(((unsigned)draft->unit + 1u) % 4u);
        draft->range_milli = 0; /* Require a new number in the new physical unit. */
        break;
    case SCALE_RANGE:
        u->edit_value = draft->range_milli;
        page(u, ST_CAL_UI_SCALE_RANGE, 5);
        break;
    case SCALE_SENS:
        u->edit_value = (uint32_t)(draft->sensitivity_uv_v < 0 ? -draft->sensitivity_uv_v : draft->sensitivity_uv_v);
        page(u, ST_CAL_UI_SCALE_SENS, 0);
        break;
    case SCALE_SIGN: draft->sensitivity_uv_v = (int16_t)-draft->sensitivity_uv_v; break;
    case SCALE_SAVE:
        if (!idle)
            u->local_error = ST_CAL_BUSY;
        else if (!Scale_IsConfigValid(*draft))
            u->local_error = ST_CAL_REFERENCE;
        else if (u->port.scale_config(u->port.ctx, draft) != ST_SCALE_REQUEST_OK)
            u->local_error = ST_CAL_LINK;
        else
            page(u, ST_CAL_UI_SCALE_SAVING, 0);
        break;
    }
    return false;
}
static bool send(st_cal_ui *u, st_cal_action action, const st_cal_reference *ref, bool idle)
{
    if (action != ST_CAL_ACTION_CANCEL && !idle)
    {
        u->view.error = ST_CAL_BUSY;
        u->local_error = ST_CAL_BUSY;
        return false;
    }
    if (!u->port.request || !u->port.request(u->port.ctx, action, ref))
    {
        refresh(u);
        u->local_error = u->view.error ? u->view.error : ST_CAL_LINK;
        return false;
    }
    refresh(u);
    return true;
}
static unsigned options(const st_cal_ui *u)
{
    switch (u->page)
    {
    case ST_CAL_UI_LOAD_KIND:
        return 3;
    case ST_CAL_UI_PRESETS:
        return PRESET_COUNT + 1;
    case ST_CAL_UI_UNITS:
        return 4;
    case ST_CAL_UI_EDITOR:
        return DIGITS + 2;
    case ST_CAL_UI_GRAVITY:
        return GRAVITY_DIGITS + 2;
    case ST_CAL_UI_REFERENCE:
        return u->draft.unit == ST_CAL_NEWTONS ? REFERENCE_USE + 1 : REFERENCE_GRAVITY + 1;
    case ST_CAL_UI_INTRO:
    case ST_CAL_UI_ZERO:
    case ST_CAL_UI_LOAD:
    case ST_CAL_UI_REVIEW:
        return 2;
    default:
        return 1;
    }
}
static bool cancel(st_cal_ui *u)
{
    if (!send(u, ST_CAL_ACTION_CANCEL, NULL, true))
        return false;
    if (u->view.pending)
    {
        page(u, ST_CAL_UI_RESULT, 0);
        return false;
    }
    return true;
}
static bool back(st_cal_ui *u)
{
    switch (u->page)
    {
    case ST_CAL_UI_GRAVITY:
        if (u->editing)
        {
            u->gravity_value = u->edit_backup;
            u->editing = false;
            return false;
        }
        page(u, ST_CAL_UI_REFERENCE, REFERENCE_GRAVITY);
        return false;
    case ST_CAL_UI_EDITOR:
        if (u->editing)
        {
            u->edit_value = u->edit_backup;
            u->editing = false;
            return false;
        }
        page(u, ST_CAL_UI_UNITS, 3);
        return false;
    case ST_CAL_UI_UNITS:
    case ST_CAL_UI_PRESETS:
        page(u, ST_CAL_UI_LOAD_KIND, 2);
        return false;
    case ST_CAL_UI_REFERENCE:
        page(u, u->reference_parent,
             u->reference_parent == ST_CAL_UI_EDITOR ? EDITOR_BACK : PRESET_COUNT);
        return false;
    case ST_CAL_UI_LOAD:
        page(u, ST_CAL_UI_LOAD_KIND, 2);
        return false;
    default:
        return cancel(u);
    }
}
static const char *Calibration_GetSetupMessage(const st_cal_view *view)
{
    if (view->configured || view->pending || view->uncertain)
        return NULL;
    switch (view->error)
    {
    case ST_CAL_CONFIG_FILE_MISSING:
    case ST_CAL_TF_MOUNT_FAILED:
    case ST_CAL_TF_ABSENT:
    case ST_CAL_STORAGE_ERROR:
    case ST_CAL_CONFIG: return Calibration_GetErrorText(view->error);
    default: return NULL;
    }
}
bool st_cal_ui_handle(st_cal_ui *u, st_cal_ui_event event, bool idle)
{
    refresh(u);
    if (u->page >= ST_CAL_UI_SCALE)
        return Scale_HandleMenu(u, event, idle);
    if (Calibration_GetSetupMessage(&u->view))
        return event == ST_CAL_UI_PRESS || event == ST_CAL_UI_BACK;
    if (u->view.pending)
        return event == ST_CAL_UI_BACK;
    if (event == ST_CAL_UI_BACK)
        return back(u);
    if (event == ST_CAL_UI_NEXT || event == ST_CAL_UI_PREV)
    {
        if (u->editing && (u->page == ST_CAL_UI_EDITOR || u->page == ST_CAL_UI_GRAVITY))
        {
            bool gravity = u->page == ST_CAL_UI_GRAVITY;
            uint32_t *value = gravity ? &u->gravity_value : &u->edit_value;
            uint32_t place = place_value[u->selection + (gravity ? DIGITS - GRAVITY_DIGITS : 0)];
            uint32_t digit = (*value / place) % 10;
            uint32_t next = (digit + (event == ST_CAL_UI_NEXT ? 1u : 9u)) % 10u;
            *value = *value - digit * place + next * place;
        }
        else
        {
            unsigned count = options(u);
            u->selection = (u->selection + (event == ST_CAL_UI_NEXT ? 1 : count - 1)) % count;
        }
        u->local_error = false;
        return false;
    }
    if (event != ST_CAL_UI_PRESS)
        return false;
    switch (u->page)
    {
    case ST_CAL_UI_INTRO:
        if (u->selection == 1)
            return cancel(u);
        if (send(u, ST_CAL_ACTION_BEGIN, NULL, idle))
            page(u, ST_CAL_UI_ZERO, 1);
        return false;
    case ST_CAL_UI_ZERO:
        if (u->selection == 1)
            return cancel(u);
        if (send(u, ST_CAL_ACTION_ZERO, NULL, idle))
            page(u, ST_CAL_UI_WAIT_ZERO, 0);
        return false;
    case ST_CAL_UI_WAIT_ZERO:
    case ST_CAL_UI_WAIT_LOAD:
        return cancel(u);
    case ST_CAL_UI_LOAD_KIND:
        if (u->selection == 2)
            return cancel(u);
        page(u, u->selection == 0 ? ST_CAL_UI_PRESETS : ST_CAL_UI_UNITS,
             u->selection == 0 ? PRESET_COUNT : 3);
        return false;
    case ST_CAL_UI_PRESETS:
        if (u->selection == PRESET_COUNT)
        {
            page(u, ST_CAL_UI_LOAD_KIND, 2);
            return false;
        }
        if (!send(u, ST_CAL_ACTION_REFERENCE_CLEAR, NULL, idle))
            return false;
        u->draft = presets[u->selection];
        u->reference_parent = ST_CAL_UI_PRESETS;
        page(u, ST_CAL_UI_REFERENCE, REFERENCE_BACK);
        return false;
    case ST_CAL_UI_UNITS:
        if (u->selection == 3)
        {
            page(u, ST_CAL_UI_LOAD_KIND, 2);
            return false;
        }
        if (!send(u, ST_CAL_ACTION_REFERENCE_CLEAR, NULL, idle))
            return false;
        u->unit_reset = true;
        u->draft = (st_cal_reference){.unit = (st_cal_unit)u->selection,
                                      .gravity_um_s2 =
                                          u->selection == ST_CAL_NEWTONS ? 0 : ST_CAL_G0_UM_S2};
        u->edit_value = 0;
        page(u, ST_CAL_UI_EDITOR, EDITOR_BACK);
        return false; /* Explicit clear; never reinterpret a numeric value in a new unit. */
    case ST_CAL_UI_EDITOR:
    case ST_CAL_UI_GRAVITY:
    {
        bool gravity = u->page == ST_CAL_UI_GRAVITY;
        unsigned digits = gravity ? GRAVITY_DIGITS : DIGITS;
        if (u->editing)
        {
            u->editing = false;
            return false;
        }
        if (u->selection < digits)
        {
            u->unit_reset = false;
            u->edit_backup = gravity ? u->gravity_value : u->edit_value;
            u->editing = true;
            return false;
        }
        if (u->selection == digits + 1)
            return back(u);
        if (gravity)
        {
            if (u->gravity_value < ST_CAL_GRAVITY_MIN_UM_S2 ||
                u->gravity_value > ST_CAL_GRAVITY_MAX_UM_S2)
            {
                u->local_error = ST_CAL_REFERENCE;
                return false;
            }
            u->draft.gravity_um_s2 = u->gravity_value;
            page(u, ST_CAL_UI_REFERENCE, REFERENCE_USE);
            return false;
        }
        u->draft.milli_units = u->edit_value;
        {
            int64_t force;
            if (!st_cal_reference_force(u->draft, &force))
            {
                u->view.error = ST_CAL_REFERENCE;
                u->local_error = ST_CAL_REFERENCE;
                return false;
            }
        }
        u->reference_parent = ST_CAL_UI_EDITOR;
        page(u, ST_CAL_UI_REFERENCE, REFERENCE_BACK);
        return false;
    }
    case ST_CAL_UI_REFERENCE:
        if (u->selection == REFERENCE_BACK)
            return back(u);
        if (u->selection == REFERENCE_GRAVITY)
        {
            u->gravity_value = u->draft.gravity_um_s2;
            page(u, ST_CAL_UI_GRAVITY, 3);
            return false;
        }
        if (send(u, ST_CAL_ACTION_REFERENCE, &u->draft, idle))
            page(u, ST_CAL_UI_LOAD, 1);
        return false;
    case ST_CAL_UI_LOAD:
        if (u->selection == 1)
        {
            page(u, ST_CAL_UI_LOAD_KIND, 2);
            return false;
        }
        if (send(u, ST_CAL_ACTION_LOAD, NULL, idle))
            page(u, ST_CAL_UI_WAIT_LOAD, 0);
        return false;
    case ST_CAL_UI_REVIEW:
        if (u->selection == 1)
            return cancel(u);
        if (send(u, ST_CAL_ACTION_SAVE, NULL, idle))
            page(u, ST_CAL_UI_RESULT, 0);
        return false;
    case ST_CAL_UI_RESULT:
        return true;
    default:
        return false;
    }
}
static void Scale_DrawSettings(const st_cal_ui *u, st_cal_panel *panel)
{
    const StScaleConfig *d = &u->scale_draft;
    int sensitivity = d->sensitivity_uv_v;
    unsigned magnitude = (unsigned)(sensitivity < 0 ? -sensitivity : sensitivity);
    if (u->view.pending || u->view.uncertain || !u->view.scale_supported || !u->scale_loaded ||
        u->page == ST_CAL_UI_SCALE_SAVING || !u->view.configured)
    {
        const char *status = u->view.pending ? Ui_Text("等待匹配结果", "WAIT MATCHED RESULT")
            : u->view.uncertain ? Ui_Text("结果未确认", "RESULT UNKNOWN")
            : u->view.error ? Calibration_GetErrorText(u->view.error)
            : !u->view.scale_supported ? Ui_Text("请更新采集端", "UPDATE ACQ FIRMWARE")
            : u->view.request_failed ? Calibration_GetErrorText(ST_CAL_OK)
            : Ui_Text("配置已保存", "SETTINGS SAVED");
        (void)snprintf(panel->rows[1], ST_UI_ROW_BYTES, "%s", status);
        if (!u->view.pending && u->page == ST_CAL_UI_SCALE_SAVING && !u->view.uncertain &&
            !u->view.request_failed && !u->view.error && u->view.scale.nominal)
            (void)snprintf(panel->rows[2], ST_UI_ROW_BYTES, "%s", Ui_Text("空载后置零", "ZERO WITHOUT LOAD"));
        return;
    }
    if (u->page == ST_CAL_UI_SCALE)
    {
        unsigned top = u->selection < ST_OLED_ROWS ? 0 : u->selection - ST_OLED_ROWS + 1u;
        for (unsigned row = 0; row < ST_OLED_ROWS && top + row < SCALE_OPTIONS; ++row)
        {
            char *line = panel->rows[row];
            switch (top + row)
            {
            case SCALE_BACK: (void)snprintf(line, ST_UI_ROW_BYTES, "%s", Ui_Text("返回", "BACK")); break;
            case SCALE_METHOD: (void)snprintf(line, ST_UI_ROW_BYTES, "%s", d->nominal
                ? Ui_Text("方法：标称", "METHOD: NAMEPLATE") : Ui_Text("方法：校准", "METHOD: TWO POINT")); break;
            case SCALE_UNIT: (void)snprintf(line, ST_UI_ROW_BYTES, "%s %s", Ui_Text("量程单位", "RANGE UNIT"), scale_units[d->unit]); break;
            case SCALE_RANGE: (void)snprintf(line, ST_UI_ROW_BYTES, "%s %lu.%03lu %s", Ui_Text("量程", "RANGE"),
                (unsigned long)(d->range_milli / 1000u), (unsigned long)(d->range_milli % 1000u), scale_units[d->unit]); break;
            case SCALE_SENS: (void)snprintf(line, ST_UI_ROW_BYTES, "%s %u.%03u mV/V", Ui_Text("灵敏度", "SENS"), magnitude / 1000u, magnitude % 1000u); break;
            case SCALE_SIGN: (void)snprintf(line, ST_UI_ROW_BYTES, "%s %c", Ui_Text("受力方向", "SIGN"), sensitivity < 0 ? '-' : '+'); break;
            case SCALE_SAVE: (void)snprintf(line, ST_UI_ROW_BYTES, "%s", Ui_Text("保存到当前卡", "SAVE TO CARD")); break;
            }
        }
        panel->inverse_row = (uint8_t)(u->selection - top);
    }
    else
    {
        bool range = u->page == ST_CAL_UI_SCALE_RANGE;
        unsigned digits = range ? DIGITS : SCALE_SENS_DIGITS;
        unsigned point = digits - 3u;
        (void)snprintf(panel->rows[1], ST_UI_ROW_BYTES, "%0*lu.%03lu %s", (int)point,
                       (unsigned long)(u->edit_value / 1000u), (unsigned long)(u->edit_value % 1000u),
                       range ? scale_units[d->unit] : "mV/V");
        (void)snprintf(panel->rows[2], ST_UI_ROW_BYTES, "%s", Ui_Text("确认数值", "CONFIRM VALUE"));
        (void)snprintf(panel->rows[3], ST_UI_ROW_BYTES, "%s", Ui_Text("旋转选位按下编辑", "SELECT / EDIT DIGIT"));
        panel->inverse_row = u->selection < digits ? 1 : u->selection == digits ? 2 : 0;
        panel->inverse_digit = u->selection < digits;
        panel->inverse_column = (uint8_t)(u->selection + (u->selection >= point));
    }
    if (u->local_error)
        (void)snprintf(panel->rows[0], ST_UI_ROW_BYTES, "%s", Calibration_GetErrorText(u->local_error));
}
void st_cal_ui_render(st_cal_ui *u, st_cal_panel *panel)
{
    refresh(u);
    memset(panel, 0, sizeof *panel);
    const char *back_label = Ui_Text("返回", "BACK");
    (void)snprintf(panel->rows[0], ST_UI_ROW_BYTES, "%s", back_label);
    panel->inverse = true;
    panel->inverse_row = 0;
    const char *setup_message = Calibration_GetSetupMessage(&u->view);
    if (setup_message)
    {
        (void)snprintf(panel->rows[1], ST_UI_ROW_BYTES, "%s", setup_message);
        if (u->view.error == ST_CAL_TF_MOUNT_FAILED || u->view.error == ST_CAL_TF_ABSENT ||
            u->view.error == ST_CAL_STORAGE_ERROR)
            (void)snprintf(panel->rows[2], ST_UI_ROW_BYTES, "%s",
                           Ui_Text("检查卡后重启", "CHECK CARD / REBOOT"));
        return;
    }
    st_cal_error error = u->local_error ? u->local_error : u->view.error;
    switch (u->page)
    {
    case ST_CAL_UI_SCALE:
    case ST_CAL_UI_SCALE_RANGE:
    case ST_CAL_UI_SCALE_SENS:
    case ST_CAL_UI_SCALE_SAVING:
        Scale_DrawSettings(u, panel);
        return;
    case ST_CAL_UI_INTRO:
        (void)snprintf(panel->rows[1], ST_UI_ROW_BYTES, "%s",
                       u->view.configured && !u->view.active_revision
                           ? Ui_Text("尚无有效标定", "NO VALID CALIBRATION")
                           : Ui_Text("单传感器完整标定", "ONE SENSOR CAL"));
        (void)snprintf(panel->rows[2], ST_UI_ROW_BYTES, "%s",
                       Ui_Text("开始新标定", "BEGIN CALIBRATION"));
        panel->inverse_row = u->selection == 1 ? 0 : 2;
        break;
    case ST_CAL_UI_ZERO:
        (void)snprintf(panel->rows[1], ST_UI_ROW_BYTES, "%s",
                       Ui_Text("请先移除全部载荷", "REMOVE ALL LOAD"));
        (void)snprintf(panel->rows[2], ST_UI_ROW_BYTES, "%s",
                       Ui_Text("采集标定零点", "CAPTURE ZERO"));
        panel->inverse_row = u->selection == 1 ? 0 : 2;
        break;
    case ST_CAL_UI_WAIT_ZERO:
    case ST_CAL_UI_WAIT_LOAD:
        (void)snprintf(panel->rows[1], ST_UI_ROW_BYTES, "%s",
                       Ui_Text("等待稳定采样", "WAIT STABLE SAMPLES"));
        (void)snprintf(panel->rows[2], ST_UI_ROW_BYTES, "%lu/%lu", (unsigned long)u->view.samples,
                       (unsigned long)u->view.required);
        break;
    case ST_CAL_UI_LOAD_KIND:
        (void)snprintf(panel->rows[1], ST_UI_ROW_BYTES, "%s", Ui_Text("预设质量", "PRESET MASS"));
        (void)snprintf(panel->rows[2], ST_UI_ROW_BYTES, "%s",
                       Ui_Text("自定义参考值", "CUSTOM REFERENCE"));
        panel->inverse_row = u->selection == 2 ? 0 : (uint8_t)(u->selection + 1u);
        break;
    case ST_CAL_UI_PRESETS:
    {
        unsigned selected = u->selection == PRESET_COUNT ? 0 : u->selection + 1u;
        unsigned top = selected < ST_OLED_ROWS ? 0 : selected - ST_OLED_ROWS + 1u;
        memset(panel->rows, 0, sizeof panel->rows);
        for (unsigned row = 0; row < ST_OLED_ROWS && top + row <= PRESET_COUNT; row++)
        {
            unsigned item = top + row;
            if (!item)
                (void)snprintf(panel->rows[row], ST_UI_ROW_BYTES, "%s", back_label);
            else
                value_text(panel->rows[row], ST_UI_ROW_BYTES, presets[item - 1u], false);
        }
        panel->inverse_row = (uint8_t)(selected - top);
        break;
    }
    case ST_CAL_UI_UNITS:
        (void)snprintf(panel->rows[1], ST_UI_ROW_BYTES, "%s", Ui_Text("克  g", "GRAMS  g"));
        (void)snprintf(panel->rows[2], ST_UI_ROW_BYTES, "%s", Ui_Text("千克  kg", "KILOGRAMS  kg"));
        (void)snprintf(panel->rows[3], ST_UI_ROW_BYTES, "%s", Ui_Text("牛顿  N", "NEWTONS  N"));
        panel->inverse_row = u->selection == 3 ? 0 : (uint8_t)(u->selection + 1u);
        break;
    case ST_CAL_UI_EDITOR:
    case ST_CAL_UI_GRAVITY:
    {
        bool gravity = u->page == ST_CAL_UI_GRAVITY;
        unsigned digits = gravity ? GRAVITY_DIGITS : DIGITS;
        if (gravity)
            (void)snprintf(panel->rows[1], ST_UI_ROW_BYTES, "%02lu.%06lu m/s2",
                           (unsigned long)(u->gravity_value / 1000000u),
                           (unsigned long)(u->gravity_value % 1000000u));
        else
        {
            st_cal_reference reference = u->draft;
            reference.milli_units = u->edit_value;
            value_text(panel->rows[1], ST_UI_ROW_BYTES, reference, true);
        }
        (void)snprintf(panel->rows[2], ST_UI_ROW_BYTES, "%s",
                       gravity ? Ui_Text("确认重力加速度", "CONFIRM GRAVITY")
                               : Ui_Text("确认参考值", "CONFIRM VALUE"));
        (void)snprintf(panel->rows[3], ST_UI_ROW_BYTES, "%s",
                       !gravity && u->unit_reset ? Ui_Text("单位变化数值已清零", "UNIT: VALUE CLEARED")
                                                 : Ui_Text("旋转选位按下编辑", "SELECT / EDIT DIGIT"));
        panel->inverse_row = u->selection == digits + 1 ? 0 : u->selection == digits ? 2 : 1;
        if (u->selection < digits)
        {
            unsigned integer_digits = gravity ? 2u : 6u;
            panel->inverse_digit = true;
            panel->inverse_column = (uint8_t)(u->selection + (u->selection >= integer_digits));
        }
        break;
    }
    case ST_CAL_UI_REFERENCE:
        value_text(panel->rows[1], ST_UI_ROW_BYTES, u->draft, false);
        (void)snprintf(panel->rows[2], ST_UI_ROW_BYTES, "%s",
                       Ui_Text("使用此参考值", "USE REFERENCE"));
        if (u->draft.unit != ST_CAL_NEWTONS)
            (void)snprintf(panel->rows[3], ST_UI_ROW_BYTES, "%s g=%lu.%06lu m/s2",
                           Ui_Text("改", "EDIT"), (unsigned long)(u->draft.gravity_um_s2 / 1000000u),
                           (unsigned long)(u->draft.gravity_um_s2 % 1000000u));
        /* Row 1 displays the value. The encoder visits only action rows 0, 2, 3. */
        panel->inverse_row = u->selection == REFERENCE_BACK ? 0 : (uint8_t)(u->selection + 1);
        break;
    case ST_CAL_UI_LOAD:
        value_text(panel->rows[1], ST_UI_ROW_BYTES, u->view.reference, false);
        (void)snprintf(panel->rows[2], ST_UI_ROW_BYTES, "%s",
                       Ui_Text("采集已知载荷", "CAPTURE KNOWN LOAD"));
        panel->inverse_row = u->selection == 1 ? 0 : 2;
        break;
    case ST_CAL_UI_REVIEW:
        (void)snprintf(panel->rows[1], ST_UI_ROW_BYTES, "%s %ld", Ui_Text("零点", "ZERO"),
                       (long)u->view.zero_raw);
        coefficient_text(panel->rows[2], u->view.slope_nn);
        (void)snprintf(panel->rows[3], ST_UI_ROW_BYTES, "%s",
                       Ui_Text("保存新标定", "SAVE NEW CALIBRATION"));
        panel->inverse_row = u->selection == 1 ? 0 : 3;
        break;
    case ST_CAL_UI_RESULT:
        (void)snprintf(
            panel->rows[1], ST_UI_ROW_BYTES, "%s",
            u->view.uncertain                   ? Ui_Text("结果未确认", "RESULT UNKNOWN")
            : u->view.state == ST_CAL_COMMITTED ? Ui_Text("标定已保存", "CALIBRATION SAVED")
            : u->view.state == ST_CAL_CANCELLED ? Ui_Text("标定已取消", "CALIBRATION CANCELED")
                                                : Ui_Text("标定失败", "CALIBRATION FAILED"));
        if (error == ST_CAL_SPAN && u->view.state == ST_CAL_FAILED && !u->view.uncertain)
        {
            (void)snprintf(panel->rows[1], ST_UI_ROW_BYTES, "%s", Calibration_GetErrorText(error));
            (void)snprintf(panel->rows[2], ST_UI_ROW_BYTES, "%s %ld", Ui_Text("空载均值", "ZERO MEAN"),
                           (long)u->view.zero_raw);
            (void)snprintf(panel->rows[3], ST_UI_ROW_BYTES, "%s %ld", Ui_Text("加载均值", "LOAD MEAN"),
                           (long)u->view.loaded_raw);
        }
        else if (error || u->view.request_failed)
            (void)snprintf(panel->rows[2], ST_UI_ROW_BYTES, "%s", Calibration_GetErrorText(error));
        break;
    }
    if (u->view.pending)
    {
        (void)snprintf(panel->rows[1], ST_UI_ROW_BYTES, "%s",
                       Ui_Text("等待匹配结果", "WAIT MATCHED RESULT"));
        panel->inverse_row = 0;
        panel->inverse_digit = false;
    }
    else if (u->page != ST_CAL_UI_RESULT && error)
    {
        const char *reason = u->page == ST_CAL_UI_GRAVITY && u->local_error == ST_CAL_REFERENCE
                                 ? Ui_Text("允许 9 至 11 m/s2", "RANGE 9 TO 11 m/s2")
                                 : Calibration_GetErrorText(error);
        unsigned row = u->page == ST_CAL_UI_REFERENCE ? 1u : 3u;
        (void)snprintf(panel->rows[row], ST_UI_ROW_BYTES, "%s", reason);
    }
}
