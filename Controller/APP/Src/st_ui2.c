#include "st_ui.h"
#include <stdio.h>
#include <string.h>
enum
{
    UI_START_CAPTURE = 1,
    UI_ARM_OUTPUT,
    UI_FIRE_OUTPUT,
    UI_ZERO_SENSOR
};
static bool Ui_IsMode(st_ui_page page)
{
    return page == ST_UI_CAPTURE || page == ST_UI_COMBINED || page == ST_UI_IGNITION_ONLY;
}
static st_ui_page Ui_ModePage(StTaskMode mode)
{
    return mode == ST_TASK_COMBINED ? ST_UI_COMBINED
           : mode == ST_TASK_OUTPUT ? ST_UI_IGNITION_ONLY
                                    : ST_UI_CAPTURE;
}
unsigned Ui_GetItemCount(const st_ui *ui)
{
    if (ui->page == ST_UI_HOME || ui->page == ST_UI_CAPTURE || ui->page == ST_UI_COMBINED ||
        ui->page == ST_UI_SETTINGS)
        return 4;
    if (ui->page == ST_UI_IGNITION_ONLY || ui->page == ST_UI_CONFIRM)
        return 2;
    return ui->page == ST_UI_STATUS ? ST_UI_STATUS_COUNT : 1u;
}
static unsigned Ui_VisibleItems(const st_ui *ui)
{
    return ui->page == ST_UI_HOME || Ui_IsMode(ui->page) ? ST_OLED_ROWS : ST_UI_LIST_ROWS;
}
static void Ui_Open(st_ui *ui, st_ui_page page)
{
    ui->page = page;
    ui->selection = 0;
    ui->top = 0;
    ui->notice = ST_UI_NOTICE_NONE;
}
static void Ui_Confirm(st_ui *ui, uint8_t action)
{
    ui->parent = ui->page;
    Ui_Open(ui, ST_UI_CONFIRM);
    ui->confirm_action = action;
}
static bool Ui_Cancel(st_ui *ui, st2_client *client, uint32_t now)
{
    if (ui->page == ST_UI_CONFIRM)
    {
        if (ui->confirm_action == UI_FIRE_OUTPUT && client->ignition &&
            client->ignition->have_grant)
            (void)IgnitionClient_RequestDisarm(client->ignition, now);
        Ui_Open(ui, ui->parent);
        return false;
    }
    if (ui->page == ST_UI_SETTINGS)
    {
        Ui_Open(ui, Ui_ModePage(ui->mode));
        return false;
    }
    Ui_Open(ui, ST_UI_HOME);
    return false; /* Navigation never sends capture STOP. */
}
static bool Ui_Start(st_ui *ui, st2_client *client)
{
    if (Task_IsActive(&client->task))
    {
        if (ui->mode == ST_TASK_COMBINED && client->task.mode == ST_TASK_COMBINED &&
            client->task.state == ST_TASK_RUNNING && !client->output_started)
            Ui_Confirm(ui,
                       UI_ARM_OUTPUT); /* A separate execution confirmation, not another task. */
        return false;
    }
    if (client->task.state == ST_TASK_UNKNOWN)
    {
        ui->notice = ST_UI_NOTICE_STATE;
        return false;
    }
    Ui_Confirm(ui, ui->mode == ST_TASK_OUTPUT ? UI_ARM_OUTPUT : UI_START_CAPTURE);
    return false;
}
bool st_ui2_handle(st_ui *ui, st_ui_event event, st2_client *client, uint32_t now)
{
    ui->notice = ST_UI_NOTICE_NONE;
    if (ui->page == ST_UI_CALIBRATION)
    {
        bool idle = st2_client_fresh(client, now) && (client->flags & 7u) == ST_IDLE;
        if (ui->calibration && st_cal_ui_handle(ui->calibration, (st_cal_ui_event)event, idle))
            Ui_Open(ui, ST_UI_SETTINGS);
        return false;
    }
    if (event == ST_UI_BACK)
        return Ui_Cancel(ui, client, now);
    unsigned count = Ui_GetItemCount(ui);
    if (event == ST_UI_NEXT || event == ST_UI_PREV)
    {
        unsigned visible = Ui_VisibleItems(ui);
        ui->selection = (ui->selection + (event == ST_UI_NEXT ? 1u : count - 1u)) % count;
        if (ui->selection < ui->top)
            ui->top = ui->selection;
        if (ui->selection >= ui->top + visible)
            ui->top = ui->selection - visible + 1u;
        return false;
    }
    if (event != ST_UI_PRESS)
        return false;
    if (ui->page == ST_UI_HOME)
    {
        static const st_ui_page pages[] = {ST_UI_CAPTURE, ST_UI_COMBINED, ST_UI_IGNITION_ONLY,
                                           ST_UI_STATUS};
        unsigned selection = ui->selection;
        if (selection < 3)
            ui->mode = (StTaskMode)(selection == 0   ? ST_TASK_CAPTURE
                                    : selection == 1 ? ST_TASK_COMBINED
                                                     : ST_TASK_OUTPUT);
        Ui_Open(ui, pages[selection]);
        return false;
    }
    if (ui->selection == 0)
        return Ui_Cancel(ui, client, now);
    if (Ui_IsMode(ui->page))
    {
        if (ui->selection == 1)
            return Ui_Start(ui, client);
        if (ui->selection == 2)
        {
            /* Recording STOP also revokes pending execution at the receiver.
             * Do not depend on a second RF packet to make STOP safe. */
            ui->await_arm = false;
            if (client->ignition)
                client->ignition->have_grant = false;
            return st2_client_command(client, ST2_STOP, now);
        }
        if (ui->selection == 3)
        {
            Ui_Open(ui, ST_UI_SETTINGS);
            return false;
        }
    }
    if (ui->page == ST_UI_CONFIRM)
    {
        uint8_t action = ui->confirm_action;
        st_ui_page parent = ui->parent;
        Ui_Open(ui, parent);
        if (!st2_client_fresh(client, now) || client->pending || client->need_recovery)
        {
            ui->notice = ST_UI_NOTICE_LINK;
            return false;
        }
        if (action == UI_START_CAPTURE)
        {
            client->task.mode = ui->mode;
            client->output_started = false;
            return st2_client_command(client, ST2_START, now);
        }
        if (action == UI_ZERO_SENSOR)
            return Link_RequestSensor(client, 7, false, now);
        IgnitionClient *output = client->ignition;
        if (!output || output->pending)
            return false;
        output->transaction_source = &client->next_command;
        if (action == UI_ARM_OUTPUT)
        {
            if (client->output_started && client->task.state != ST_TASK_COMPLETED &&
                client->task.state != ST_TASK_STOPPED)
                return false;
            client->output_started = false;
            if (!output->profile_id)
            {
                (void)IgnitionClient_Query(output, true, 0, now);
                ui->notice = ST_UI_NOTICE_STATE;
                return false;
            }
            if (IgnitionClient_RequestArm(output, ui->mode == ST_TASK_COMBINED ? 2 : 1,
                                          output->profile_id, now) != IGNITION_REQUEST_OK)
                return false;
            if (ui->mode == ST_TASK_OUTPUT)
            {
                uint32_t id = st_get32(output->request + IGNITION_ID_OFFSET);
                if (Task_Begin(&client->task, ST_TASK_OUTPUT, id) != ST_TASK_OK)
                {
                    IgnitionClient_Fail(output);
                    return false;
                }
            }
            ui->await_arm = true;
            return true;
        }
        if (action == UI_FIRE_OUTPUT &&
            IgnitionClient_RequestFire(output, now) == IGNITION_REQUEST_OK)
        {
            ui->ignition_target = st_get32(output->request + IGNITION_ID_OFFSET);
            client->output_started = true;
            return true;
        }
        return false;
    }
    if (ui->page == ST_UI_SETTINGS)
    {
        if (ui->selection == 1)
        {
            Ui_Confirm(ui, UI_ZERO_SENSOR);
            return false;
        }
        if (ui->selection == 2)
        {
            if ((client->flags & 7u) != ST_IDLE || !ui->calibration)
                return false;
            st_cal_ui_open(ui->calibration);
            Ui_Open(ui, ST_UI_CALIBRATION);
            return false;
        }
        if (!client->sensor_have_view)
            return Link_RequestSensor(client, 0, false, now);
        return Link_RequestSensor(client, 8, client->sensor_view[1] == 0, now);
    }
    if (ui->page == ST_UI_STATUS)
    {
        if (ui->selection == ST_UI_STATUS_LINK_TEST || ui->selection == ST_UI_STATUS_ADC ||
            ui->selection == ST_UI_STATUS_QUALITY)
            return Link_QueryDetails(client, now) == ST_LINK_REQUEST_OK;
        if (ui->selection == ST_UI_STATUS_RECONNECT)
            return st2_client_connect(client, now);
        if (ui->selection == ST_UI_STATUS_SENSOR)
            return Link_RequestSensor(client, 0, false, now);
    }
    return false;
}
void st_ui2_service(st_ui *ui, st2_client *client, uint32_t now)
{
    IgnitionClient *output = client->ignition;
    if (output)
    {
        output->transaction_source = &client->next_command;
        if (output->have_grant && (int32_t)(now - output->grant_deadline_ms) >= 0)
            output->have_grant = false;
        if (ui->await_arm && !output->pending)
        {
            ui->await_arm = false;
            if (output->have_grant && Ui_IsMode(ui->page))
            {
                Ui_Confirm(ui, UI_FIRE_OUTPUT);
            }
            else if (output->have_grant)
                (void)IgnitionClient_RequestDisarm(output, now);
        }
        if (!output->pending && !client->pending && st2_client_fresh(client, now) &&
            (uint32_t)(now - ui->ignition_poll_ms) >= ST_LINK_HEARTBEAT_MS)
        {
            ui->ignition_poll_ms = now;
            if (output->state == IGNITION_LOCKOUT && client->output_started)
                (void)IgnitionClient_RequestDisarm(output, now);
            else if (!output->have_grant && ((Ui_IsMode(ui->page) && ui->mode != ST_TASK_CAPTURE &&
                                              !output->have_details) ||
                                             (client->output_started &&
                                              (output->state == IGNITION_FIRING ||
                                               output->operation == IGNITION_OPERATION_UNKNOWN)) ||
                                             (output->state == IGNITION_ARMED)))
                (void)IgnitionClient_Query(output, !output->have_details, ui->ignition_target, now);
        }
    }
    if (ui->page == ST_UI_SETTINGS && !client->pending &&
        (!client->sensor_have_view || (uint32_t)(now - ui->sensor_poll_ms) >= ST_LINK_HEARTBEAT_MS))
    {
        ui->sensor_poll_ms = now;
        (void)Link_RequestSensor(client, 0, false, now);
    }
}
static const char *Ui_TaskState(const st2_client *client, uint32_t now)
{
    static const char *zh[] = {"空闲",   "启动中", "采集中",   "停止中",
                               "已结束", "已停止", "确定失败", "未确认"};
    static const char *en[] = {"IDLE",  "STARTING", "RECORDING", "STOPPING",
                               "ENDED", "STOPPED",  "FAILED",    "UNKNOWN"};
    unsigned state = (unsigned)client->task.state;
    if (Task_IsActive(&client->task) && !st2_client_fresh(client, now))
        state = ST_TASK_UNKNOWN;
    if (state > ST_TASK_UNKNOWN)
        state = ST_TASK_UNKNOWN;
    if (state == ST_TASK_RUNNING && client->task.mode == ST_TASK_OUTPUT)
        return Ui_Text("控制中", "ACTIVE");
    if (state == ST_TASK_STARTING && client->task.mode == ST_TASK_OUTPUT && client->ignition &&
        client->ignition->have_grant)
        return Ui_Text("已准备", "PREPARED");
    return Ui_Text(zh[state], en[state]);
}
static const char *Ui_ModeTitle(st_ui_page page)
{
    if (page == ST_UI_COMBINED)
        return Ui_Text("采集+点火", "REC + OUT");
    return page == ST_UI_IGNITION_ONLY ? Ui_Text("仅点火", "OUTPUT")
                                       : Ui_Text("仅采集", "CAPTURE");
}
static const char *Ui_ModeState(const st_ui *ui, const st2_client *client, uint32_t now)
{
    if (ui->notice == ST_UI_NOTICE_LINK)
        return Ui_Text("链路忙", "LINK BUSY");
    if (ui->notice == ST_UI_NOTICE_STATE)
        return Ui_Text("状态未确认", "UNKNOWN");
    return client->task.mode == ui->mode ? Ui_TaskState(client, now) : Ui_Text("空闲", "IDLE");
}
static void Ui_GetStatusLine(const st2_client *client, uint32_t now, unsigned item, char *line)
{
    bool fresh = st2_client_fresh(client, now);
    const char *text = "";
    switch (item)
    {
    case ST_UI_STATUS_BACK:
        text = Ui_Text("返回", "BACK");
        break;
    case ST_UI_STATUS_LINK_TEST:
        text = Ui_Text("查询链路", "LINK TEST");
        if (client->pending && client->request.type == ST2_DETAILS_QUERY)
            text = Ui_Text("查询链路·查询中", "LINK TEST / WAIT");
        else if (fresh && client->details.complete &&
                 (uint32_t)(now - client->details_received_ms) < ST_LINK_LOST_MS)
            text = Ui_Text("查询链路·已确认", "LINK TEST / OK");
        break;
    case ST_UI_STATUS_TF:
    {
        unsigned tf = fresh ? (client->flags >> 3) & 3u : ST2_TF_UNKNOWN;
        const char *state = tf == ST2_TF_READY   ? Ui_Text("正常", "READY")
                            : tf == ST2_TF_OPEN  ? Ui_Text("记录中", "OPEN")
                            : tf == ST2_TF_FAULT ? Ui_Text("故障", "FAULT")
                                                 : Ui_Text("未知", "UNKNOWN");
        (void)snprintf(line, ST_UI_ROW_BYTES, "TF: %s", state);
        return;
    }
    case ST_UI_STATUS_ADC:
        text = Ui_Text("ADC：未知", "ADC: UNKNOWN");
        if (!fresh)
            break;
        if (client->details.complete &&
            (uint32_t)(now - client->details_received_ms) < ST_LINK_LOST_MS)
        {
            (void)snprintf(line, ST_UI_ROW_BYTES, "ADC %luHz %ums",
                           (unsigned long)(st_get32(client->details.data) / 1000u),
                           (unsigned)st_get16(client->details.data + 20));
            return;
        }
        text = (client->flags & 64u) ? Ui_Text("ADC：采样新鲜", "ADC: FRESH")
                                     : Ui_Text("ADC：无新数据", "ADC: NO FRESH DATA");
        break;
    case ST_UI_STATUS_QUALITY:
        text = !fresh                 ? Ui_Text("质量：未知", "QUALITY: UNKNOWN")
               : (client->flags & 128u) ? Ui_Text("质量：需查询", "QUALITY: CHECK")
                                         : Ui_Text("质量：正常", "QUALITY: OK");
        break;
    case ST_UI_STATUS_SENSOR:
        text = Ui_Text("查询传感器", "QUERY SENSOR");
        break;
    case ST_UI_STATUS_RECONNECT:
        text = Ui_Text("恢复连接", "RESUME LINK");
        break;
    }
    (void)snprintf(line, ST_UI_ROW_BYTES, "%s", text);
}
static void Ui_GetLine(const st_ui *ui, const st2_client *client, uint32_t now, unsigned item,
                       char *line)
{
    const char *text = "";
    if (ui->page == ST_UI_HOME)
    {
        static const char *zh[] = {"仅采集", "采集+点火", "仅点火", "状态"};
        static const char *en[] = {"CAPTURE", "REC + OUT", "OUTPUT", "STATUS"};
        text = Ui_Text(zh[item], en[item]);
    }
    else if (Ui_IsMode(ui->page))
    {
        static const char *zh[] = {"返回", "开始", "停止", "传感器"};
        static const char *en[] = {"BACK", "START", "STOP", "SENSOR"};
        text = Ui_Text(zh[item], en[item]);
    }
    else if (ui->page == ST_UI_CONFIRM)
        text = item == 0                                ? Ui_Text("返回", "BACK")
               : ui->confirm_action == UI_START_CAPTURE ? Ui_Text("确认开始", "CONFIRM START")
               : ui->confirm_action == UI_ARM_OUTPUT    ? Ui_Text("确认准备", "CONFIRM ARM")
               : ui->confirm_action == UI_FIRE_OUTPUT   ? Ui_Text("确认控制动作", "CONFIRM OUTPUT")
                                                        : Ui_Text("确认无载荷置零", "ZERO: NO LOAD");
    else if (ui->page == ST_UI_SETTINGS)
    {
        if (item == 3)
        {
            (void)snprintf(line, ST_UI_ROW_BYTES, "%s%s", Ui_Text("自动置零：", "AUTO ZERO: "),
                           !client->sensor_have_view ? Ui_Text("未知", "UNKNOWN")
                           : client->sensor_view[1]  ? Ui_Text("开", "ON")
                                                     : Ui_Text("关", "OFF"));
            return;
        }
        text = item == 0   ? Ui_Text("返回", "BACK")
               : item == 1 ? Ui_Text("置零", "ZERO")
                           : Ui_Text("重新标定", "RECALIBRATE");
    }
    else if (ui->page == ST_UI_STATUS)
    {
        Ui_GetStatusLine(client, now, item, line);
        return;
    }
    (void)snprintf(line, ST_UI_ROW_BYTES, "%s", text);
}
static void Ui_BatteryText(char text[ST_UI_VOLTAGE_TEXT_BYTES], const char *label, uint32_t mv,
                           bool valid)
{
    if (valid && mv < 10000u)
        (void)snprintf(text, ST_UI_VOLTAGE_TEXT_BYTES, "%s%lu.%03luV", label,
                       (unsigned long)(mv / 1000u), (unsigned long)(mv % 1000u));
    else
        (void)snprintf(text, ST_UI_VOLTAGE_TEXT_BYTES, "%s --", label);
}
void st_ui2_render(const st_ui *ui, const st2_client *client, st_voltage_view own, uint32_t now,
                   st_ui_model *model)
{
    memset(model, 0, sizeof *model);
    if (ui->page == ST_UI_CALIBRATION && ui->calibration)
    {
        st_cal_panel panel;
        st_cal_ui_render(ui->calibration, &panel);
        memcpy(model->rows, panel.rows, sizeof model->rows);
        model->inverse = panel.inverse;
        model->inverse_row = panel.inverse_row;
        model->inverse_column = panel.inverse_column;
        model->inverse_digit = panel.inverse_digit;
        return;
    }
    model->layout = ST_UI_LAYOUT_LIST;
    if (ui->page == ST_UI_HOME)
        model->layout = ST_UI_LAYOUT_HOME;
    else if (Ui_IsMode(ui->page))
    {
        model->layout = ST_UI_LAYOUT_TASK;
        model->title = Ui_ModeTitle(ui->page);
        model->task_state = Ui_ModeState(ui, client, now);
    }
    else if (ui->page == ST_UI_CONFIRM)
        model->title = Ui_Text("确认", "CONFIRM");

    model->link_health = Link_GetHealth(client->have_status, client->received_ms, now,
                                       client->driver_fault);
    Ui_BatteryText(model->controller_voltage, Ui_Text("遥", "R"), own.mv,
                   own.kind == ST_V_MEASURED || own.kind == ST_V_LOW);
    Ui_BatteryText(model->acquisition_voltage, Ui_Text("采", "A"), client->mv,
                   model->link_health == ST_LINK_OK && st2_client_fresh(client, now) &&
                       (client->flags & 32u) != 0);

    unsigned count = Ui_GetItemCount(ui);
    unsigned visible = Ui_VisibleItems(ui);
    unsigned selected = ui->selection < count ? ui->selection : 0u;
    unsigned max_top = count > visible ? count - visible : 0u;
    unsigned top = ui->top < max_top ? ui->top : max_top;
    if (selected < top)
        top = selected;
    if (selected >= top + visible)
        top = selected - visible + 1u;
    for (unsigned row = 0; row < visible && top + row < count; row++)
        Ui_GetLine(ui, client, now, top + row, model->rows[row]);
    model->first_item = (uint8_t)top;
    model->item_count = (uint8_t)count;
    model->inverse = true;
    model->inverse_row = (uint8_t)(selected - top);
}
