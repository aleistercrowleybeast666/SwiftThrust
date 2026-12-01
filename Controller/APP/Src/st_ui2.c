#include "st_ui.h"
#include "st_session_zero.h"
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
    ui->request_id = 0;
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
static st_ui_notice Ui_RequestNotice(const st2_client *client, uint32_t now)
{
    if (client->driver_fault)
        return ST_UI_NOTICE_RADIO;
    if (!st2_client_fresh(client, now))
        return client->link == ST2_LINK_HELLO || client->link == ST2_LINK_COMMIT
                   ? ST_UI_NOTICE_RECONNECT
                   : ST_UI_NOTICE_LINK;
    if (client->need_recovery)
        return ST_UI_NOTICE_SYNC;
    if (client->pending || (client->ignition && client->ignition->pending))
        return ST_UI_NOTICE_BUSY;
    return ST_UI_NOTICE_NONE;
}
static bool Ui_TrackRequest(st_ui *ui, const st2_client *client, uint32_t now, bool queued)
{
    ui->notice_item = ui->selection;
    ui->request_id = queued ? client->request.id : 0;
    st_ui_notice problem = Ui_RequestNotice(client, now);
    ui->notice = queued ? ST_UI_NOTICE_WAIT
                        : (problem == ST_UI_NOTICE_NONE ? ST_UI_NOTICE_REJECTED : problem);
    return queued;
}
static st_ui_notice Ui_UnknownCaptureNotice(const st2_client *client)
{
    if (client->stop != ST2_STOP_NONE)
        return ST_UI_NOTICE_STOP;
    if ((client->task.mode && client->task.mode != ST_TASK_CAPTURE) ||
        (client->remote_mode && client->remote_mode != ST_TASK_CAPTURE) ||
        (client->flags & 7u) != ST_IDLE)
        return ST_UI_NOTICE_STATE;
    if (((client->flags >> 3) & 3u) != ST2_TF_READY)
        return ST_UI_NOTICE_TF;
    if (!(client->flags & 64u))
        return ST_UI_NOTICE_ADC;
    return ST_UI_NOTICE_NONE;
}
static bool Ui_Start(st_ui *ui, st2_client *client, uint32_t now)
{
    if (ui->mode == ST_TASK_CAPTURE)
    {
        ui->notice = Ui_RequestNotice(client, now);
        if (ui->notice != ST_UI_NOTICE_NONE)
            return false;
    }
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
        ui->notice = ui->mode == ST_TASK_CAPTURE ? Ui_UnknownCaptureNotice(client) : ST_UI_NOTICE_STATE;
        if (ui->notice != ST_UI_NOTICE_NONE)
            return false;
    }
    Ui_Confirm(ui, ui->mode == ST_TASK_OUTPUT ? UI_ARM_OUTPUT : UI_START_CAPTURE);
    return false;
}
bool st_ui2_handle(st_ui *ui, st_ui_event event, st2_client *client, uint32_t now)
{
    if (ui->page == ST_UI_CALIBRATION)
    {
        bool idle = st2_client_fresh(client, now) && (client->flags & 7u) == ST_IDLE;
        if (ui->calibration && st_cal_ui_handle(ui->calibration, (st_cal_ui_event)event, idle))
            Ui_Open(ui, ui->parent == ST_UI_STATUS ? ST_UI_STATUS : ST_UI_SETTINGS);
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
    ui->notice = ST_UI_NOTICE_NONE;
    ui->notice_item = ui->selection;
    ui->request_id = 0;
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
    if (ui->page == ST_UI_STATUS ? ui->selection == ST_UI_STATUS_BACK : ui->selection == 0)
        return Ui_Cancel(ui, client, now);
    if (Ui_IsMode(ui->page))
    {
        if (ui->selection == 1)
            return Ui_Start(ui, client, now);
        if (ui->selection == 2)
        {
            /* Ignition-only has no STOP: the real ignition instant is unknown,
             * so STOP cannot prove a firing will not occur. This item only
             * stops sampling. The receiver may also drop the MCU signal. */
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
        if (action == UI_ZERO_SENSOR || (action == UI_START_CAPTURE && ui->mode == ST_TASK_CAPTURE))
        {
            ui->selection = 1;
            ui->notice_item = ui->selection;
            ui->notice = Ui_RequestNotice(client, now);
            if (ui->notice != ST_UI_NOTICE_NONE)
                return false;
            if (action == UI_ZERO_SENSOR)
                return Ui_TrackRequest(ui, client, now,
                                       Link_RequestSensor(client, 7, false, now) == ST_LINK_REQUEST_OK);
            if (client->task.state == ST_TASK_UNKNOWN)
            {
                ui->notice = Ui_UnknownCaptureNotice(client);
                if (ui->notice != ST_UI_NOTICE_NONE)
                    return false;
            }
            StTaskMode previous_mode = client->task.mode;
            client->task.mode = ST_TASK_CAPTURE;
            if (st2_client_command(client, ST2_START, now))
                return true;
            client->task.mode = previous_mode;
            return Ui_TrackRequest(ui, client, now, false);
        }
        if (!st2_client_fresh(client, now) || client->pending || client->need_recovery)
        {
            ui->notice = ST_UI_NOTICE_BUSY;
            return false;
        }
        if (action == UI_START_CAPTURE)
        {
            client->task.mode = ui->mode;
            client->output_started = false;
            return st2_client_command(client, ST2_START, now);
        }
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
            ui->ignition_target = 0;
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
            ui->notice = Ui_RequestNotice(client, now);
            if (ui->notice != ST_UI_NOTICE_NONE)
                return false;
            if ((client->flags & 7u) != ST_IDLE || !ui->calibration)
                return Ui_TrackRequest(ui, client, now, false);
            st_cal_ui_open(ui->calibration);
            ui->parent = ST_UI_SETTINGS;
            Ui_Open(ui, ST_UI_CALIBRATION);
            return false;
        }
        uint8_t action = client->sensor_have_view ? 8u : 0u;
        bool queued = Link_RequestSensor(client, action, client->sensor_view[1] == 0, now) ==
                      ST_LINK_REQUEST_OK;
        return Ui_TrackRequest(ui, client, now, queued);
    }
    if (ui->page == ST_UI_STATUS)
    {
        if (ui->selection == ST_UI_STATUS_SCALE)
        {
            ui->notice = Ui_RequestNotice(client, now);
            if (ui->notice != ST_UI_NOTICE_NONE)
                return false;
            if (!ui->calibration || Calibration_OpenScaleSettings(ui->calibration) != ST_SCALE_REQUEST_OK)
                return Ui_TrackRequest(ui, client, now, false);
            ui->parent = ST_UI_STATUS;
            Ui_Open(ui, ST_UI_CALIBRATION);
            return false;
        }
        if (ui->selection == ST_UI_STATUS_LANGUAGE)
        {
            Ui_ToggleLanguage();
            return false;
        }
        if (ui->selection == ST_UI_STATUS_LINK_TEST || ui->selection == ST_UI_STATUS_TF ||
            ui->selection == ST_UI_STATUS_ADC ||
            ui->selection == ST_UI_STATUS_QUALITY)
            return Ui_TrackRequest(ui, client, now, Link_QueryDetails(client, now) == ST_LINK_REQUEST_OK);
        if (ui->selection == ST_UI_STATUS_RECONNECT)
        {
            if (!st2_client_connect(client, now))
                return Ui_TrackRequest(ui, client, now, false);
            ui->notice = ST_UI_NOTICE_RECONNECT;
            return true;
        }
        if (ui->selection == ST_UI_STATUS_SENSOR)
            return Ui_TrackRequest(ui, client, now,
                                   Link_RequestSensor(client, 0, false, now) == ST_LINK_REQUEST_OK);
    }
    return false;
}
void st_ui2_service(st_ui *ui, st2_client *client, uint32_t now)
{
    if (ui->link_generation != client->link_generation)
    {
        ui->link_generation = client->link_generation;
        ui->notice = ST_UI_NOTICE_NONE;
        ui->request_id = 0;
    }
    else if (ui->notice == ST_UI_NOTICE_RECONNECT && (client->driver_fault || client->link == ST2_LINK_DOWN))
        ui->notice = client->driver_fault ? ST_UI_NOTICE_RADIO : ST_UI_NOTICE_TIMEOUT;
    else if (ui->notice == ST_UI_NOTICE_SYNC && !client->need_recovery)
        ui->notice = ST_UI_NOTICE_NONE;
    if (ui->request_id && (!client->pending || client->request.id != ui->request_id))
    {
        bool matched = client->request.id == ui->request_id;
        ui->notice = matched && client->transaction == ST_TX_COMPLETE ? ST_UI_NOTICE_DONE
                     : matched && client->transaction == ST_TX_TIMEOUT ? ST_UI_NOTICE_TIMEOUT
                     : client->driver_fault                            ? ST_UI_NOTICE_RADIO
                     : !st2_client_fresh(client, now)                   ? ST_UI_NOTICE_LINK
                                                                        : ST_UI_NOTICE_REJECTED;
        ui->request_id = 0;
    }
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
    if (ui->page == ST_UI_SETTINGS && !client->pending && !ui->request_id &&
        Ui_RequestNotice(client, now) == ST_UI_NOTICE_NONE &&
        (uint32_t)(now - ui->sensor_poll_ms) >= ST_LINK_HEARTBEAT_MS)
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
static const char *Ui_NoticeText(st_ui_notice notice)
{
    switch (notice)
    {
    case ST_UI_NOTICE_BUSY:      return Ui_Text("链路忙", "BUSY");
    case ST_UI_NOTICE_LINK:      return Ui_Text("链路断开", "NO LINK");
    case ST_UI_NOTICE_STATE:     return Ui_Text("状态待定", "UNKNOWN");
    case ST_UI_NOTICE_RECONNECT: return Ui_Text("连接中", "CONNECTING");
    case ST_UI_NOTICE_CONNECT:   return Ui_Text("等待连接", "WAIT LINK");
    case ST_UI_NOTICE_SYNC:      return Ui_Text("同步状态", "SYNCING");
    case ST_UI_NOTICE_WAIT:      return Ui_Text("等待响应", "WAITING");
    case ST_UI_NOTICE_DONE:      return Ui_Text("已完成", "DONE");
    case ST_UI_NOTICE_TIMEOUT:   return Ui_Text("响应超时", "TIMEOUT");
    case ST_UI_NOTICE_REJECTED:  return Ui_Text("请求被拒", "REJECTED");
    case ST_UI_NOTICE_TF:        return Ui_Text("TF未就绪", "TF NOT RDY");
    case ST_UI_NOTICE_ADC:       return Ui_Text("ADC未就绪", "ADC WAIT");
    case ST_UI_NOTICE_RADIO:     return Ui_Text("射频故障", "RF FAULT");
    case ST_UI_NOTICE_STOP:      return Ui_Text("停止待定", "STOP ?");
    default:                     return "";
    }
}
static const char *Ui_ModeState(const st_ui *ui, const st2_client *client, uint32_t now)
{
    if (ui->notice != ST_UI_NOTICE_NONE)
        return Ui_NoticeText(ui->notice);
    if (ui->mode != ST_TASK_CAPTURE)
        return client->task.mode == ui->mode ? Ui_TaskState(client, now) : Ui_Text("空闲", "IDLE");
    if (client->driver_fault || !st2_client_fresh(client, now) || client->need_recovery)
        return Ui_NoticeText(Ui_RequestNotice(client, now));
    if (client->task.mode == ui->mode && client->request.type == ST2_START)
    {
        if (client->transaction == ST_TX_TIMEOUT)
            return Ui_NoticeText(ST_UI_NOTICE_TIMEOUT);
        if (client->transaction == ST_TX_REJECTED)
        {
            if (((client->flags >> 3) & 3u) != ST2_TF_READY)
                return Ui_NoticeText(ST_UI_NOTICE_TF);
            if (!(client->flags & 64u))
                return Ui_NoticeText(ST_UI_NOTICE_ADC);
            return Ui_Text("开始失败", "START FAIL");
        }
    }
    if (client->task.state == ST_TASK_UNKNOWN)
    {
        st_ui_notice problem = Ui_UnknownCaptureNotice(client);
        return problem == ST_UI_NOTICE_NONE ? Ui_Text("可采样", "READY") : Ui_NoticeText(problem);
    }
    return client->task.mode == ui->mode ? Ui_TaskState(client, now) : Ui_Text("空闲", "IDLE");
}
static bool Ui_HaveDetails(const st2_client *client, uint32_t now)
{
    return st2_client_fresh(client, now) && client->details.complete &&
           (uint32_t)(now - client->details_received_ms) < ST_LINK_LOST_MS;
}
static void Ui_FormatCount(char out[6], uint32_t count)
{
    if (count > 9999u)
        memcpy(out, "9999+", 6);
    else
        (void)snprintf(out, 6, "%lu", (unsigned long)count);
}
static void Ui_GetStatusLine(const st_ui *ui, const st2_client *client, uint32_t now, unsigned item,
                             char *line)
{
    bool fresh = st2_client_fresh(client, now);
    const char *text = "";
    if (ui->notice_item == item && ui->notice != ST_UI_NOTICE_NONE &&
        ui->notice != ST_UI_NOTICE_DONE)
    {
        (void)snprintf(line, ST_UI_ROW_BYTES, "%s", Ui_NoticeText(ui->notice));
        return;
    }
    switch (item)
    {
    case ST_UI_STATUS_BACK:
        text = Ui_Text("返回", "BACK");
        break;
    case ST_UI_STATUS_LINK_TEST:
        text = Ui_Text("查询链路", "LINK TEST");
        if (ui->notice_item == item && ui->notice == ST_UI_NOTICE_DONE && Ui_HaveDetails(client, now))
            text = Ui_Text("查询链路·已确认", "LINK TEST / OK");
        break;
    case ST_UI_STATUS_TF:
    {
        unsigned tf = fresh ? (client->flags >> 3) & 3u : ST2_TF_UNKNOWN;
        const char *state = tf == ST2_TF_READY   ? Ui_Text("正常", "READY")
                            : tf == ST2_TF_OPEN  ? Ui_Text("记录中", "OPEN")
                            : tf == ST2_TF_FAULT ? Ui_Text("故障", "FAULT")
                                                 : Ui_Text("未知", "UNKNOWN");
        if (tf == ST2_TF_FAULT && Ui_HaveDetails(client, now))
        {
            if (client->details.data[22] & ST2_TF_CARD_ABSENT)
                state = Ui_Text("未插卡", "NO CARD");
            else if (client->details.data[22] & ST2_TF_MOUNT_FAILED)
                state = Ui_Text("挂载失败", "MOUNT FAILED");
        }
        (void)snprintf(line, ST_UI_ROW_BYTES, "TF: %s", state);
        return;
    }
    case ST_UI_STATUS_ADC:
        text = Ui_Text("ADC：未知", "ADC: UNKNOWN");
        if (!fresh)
            break;
        if (Ui_HaveDetails(client, now))
        {
            uint32_t rate = st_get32(client->details.data);
            uint16_t age = st_get16(client->details.data + 20);
            if (rate)
            {
                if (age != UINT16_MAX)
                    (void)snprintf(line, ST_UI_ROW_BYTES, "ADC %luHz %ums",
                                   (unsigned long)(rate / 1000u), (unsigned)age);
                else
                    (void)snprintf(line, ST_UI_ROW_BYTES, "ADC %luHz %s",
                                   (unsigned long)(rate / 1000u), Ui_Text("无样本", "NO DATA"));
                return;
            }
        }
        text = (client->flags & 64u) ? Ui_Text("ADC：待查频率", "ADC: CHECK RATE")
                                     : Ui_Text("ADC：无有效样本", "ADC: NO VALID DATA");
        break;
    case ST_UI_STATUS_QUALITY:
        if (Ui_HaveDetails(client, now))
        {
            uint32_t drops = st_get32(client->details.data + 12);
            uint32_t errors = st_get32(client->details.data + 16);
            if ((client->flags & 128u) && !drops && !errors)
                text = Ui_Text("采样源故障", "ADC SOURCE FAULT");
            else
            {
                char drop_count[6], error_count[6];
                Ui_FormatCount(drop_count, drops);
                Ui_FormatCount(error_count, errors);
                (void)snprintf(line, ST_UI_ROW_BYTES, "%s%s %s%s", Ui_Text("丢样", "DROP "),
                               drop_count, Ui_Text("错误", "ERR "), error_count);
                return;
            }
        }
        else
            text = fresh ? Ui_Text("查询采样质量", "CHECK QUALITY") : Ui_Text("采样质量未知", "QUALITY UNKNOWN");
        break;
    case ST_UI_STATUS_SENSOR:
        text = Ui_Text("查询传感器", "QUERY SENSOR");
        if (fresh && client->sensor_have_view && ui->notice_item == item && ui->notice == ST_UI_NOTICE_DONE)
        {
            const char *zero = client->sensor_view[0] == ST_ZERO_READY ? Ui_Text("置零就绪", "ZERO READY")
                             : client->sensor_view[0] == ST_ZERO_COLLECTING ? Ui_Text("置零中", "ZERO BUSY")
                             : client->sensor_view[0] == ST_ZERO_FAILED ? Ui_Text("置零失败", "ZERO FAIL")
                                                                       : Ui_Text("未置零", "NO ZERO");
            const char *auto_zero = client->sensor_view[1] ? Ui_Text("自动开", "AUTO ON")
                                                         : Ui_Text("自动关", "AUTO OFF");
            (void)snprintf(line, ST_UI_ROW_BYTES, "%s %s", zero, auto_zero);
            return;
        }
        break;
    case ST_UI_STATUS_RECONNECT:
        text = Ui_Text("重新连接无线", "RECONNECT RADIO");
        break;
    case ST_UI_STATUS_SCALE:
        text = Ui_Text("测力配置", "FORCE SETTINGS");
        break;
    case ST_UI_STATUS_LANGUAGE:
        text = Ui_Text("语言：中文 / EN", "LANGUAGE: EN / 中文");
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
        static const char *zh[] = {"仅采集", "采集+点火", "仅点火", "状态与设置"};
        static const char *en[] = {"CAPTURE", "REC + OUT", "OUTPUT", "STATUS/SET"};
        text = Ui_Text(zh[item], en[item]);
    }
    else if (Ui_IsMode(ui->page))
    {
        static const char *zh[] = {"返回", "开始", "停止", "传感器"};
        static const char *en[] = {"BACK", "START", "STOP", "SENSOR"};
        text = Ui_Text(zh[item], en[item]);
    }
    else if (ui->page == ST_UI_CONFIRM)
        text = item == 0                            ? Ui_Text("返回", "BACK")
               : ui->confirm_action == UI_ARM_OUTPUT ? Ui_Text("确认准备", "CONFIRM ARM")
               : ui->confirm_action == UI_FIRE_OUTPUT ? Ui_Text("确认控制动作", "CONFIRM OUTPUT")
                                                     : Ui_Text("确认", "OK");
    else if (ui->page == ST_UI_SETTINGS)
    {
        if (ui->notice_item == item && ui->notice != ST_UI_NOTICE_NONE &&
            (ui->notice != ST_UI_NOTICE_DONE || item != 3 || !client->sensor_have_view))
            text = Ui_NoticeText(ui->notice);
        else if (item == 3)
        {
            (void)snprintf(line, ST_UI_ROW_BYTES, "%s%s", Ui_Text("自动置零：", "AUTO ZERO: "),
                           !client->sensor_have_view ? Ui_Text("未知", "UNKNOWN")
                           : client->sensor_view[1]  ? Ui_Text("开", "ON")
                                                     : Ui_Text("关", "OFF"));
            return;
        }
        else
            text = item == 0   ? Ui_Text("返回", "BACK")
                   : item == 1 ? Ui_Text("置零", "ZERO")
                               : Ui_Text("重新标定", "RECALIBRATE");
    }
    else if (ui->page == ST_UI_STATUS)
    {
        Ui_GetStatusLine(ui, client, now, item, line);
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
    else if (ui->page == ST_UI_CONFIRM &&
             (ui->confirm_action == UI_START_CAPTURE || ui->confirm_action == UI_ZERO_SENSOR))
    {
        model->layout = ST_UI_LAYOUT_TASK;
        model->title = ui->confirm_action == UI_START_CAPTURE ? Ui_Text("开始采样", "START SAMPLING")
                                                             : Ui_Text("无载荷置零", "NO-LOAD ZERO");
        model->task_state = "";
    }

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
