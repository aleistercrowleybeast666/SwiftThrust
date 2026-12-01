#include "st_reference.h"
_Static_assert(ST_RADIO_SF == 10 && ST_RADIO_BANDWIDTH_HZ == 812500 && ST_RADIO_CR_DENOMINATOR == 5,
               "update verified SX128x enum mapping with the physical configuration");
const uint8_t *st_ref_ignition_key(void)
{
    static const uint8_t key[16] = {0x97, 0x4d, 0xa8, 0x5c, 0x32, 0xf1, 0x6e, 0x0b,
                                    0xd2, 0x79, 0x43, 0xbc, 0x18, 0x65, 0xe0, 0xaf};
    return key;
}
st_ads_config st_ref_ads_config(bool accepted)
{
    return (st_ads_config){.clock_hz = ST_REF_ADC_HZ,
                           .reference_uv = ST_ADC_REFERENCE_UV,
                           .avdd_uv = ST_BRIDGE_EXCITATION_UV,
                           .gain = ST_REF_ADC_GAIN0,
                           .data_rate = ADS1220_RATE_2000_TURBO,
                           .operating_mode = ADS1220_MODE_TURBO,
                           .pga_bypass = true,
                           .continuous = true,
                           .electrically_verified = accepted};
}
st_radio_config st_ref_radio_config(bool accepted)
{
    return (st_radio_config){.frequency_hz = ST_REF_RADIO_HZ,
                             .power_dbm = ST_RADIO_POWER_DBM,
                             .sync_word = ST_RADIO_SYNC_WORD,
                             .modulation = {SX128X_LORA_RANGING_SF10, SX128X_LORA_RANGING_BW_800,
                                            SX128X_LORA_RANGING_CR_4_5},
                             .tx_timeout_ms = ST_RADIO_TX_TIMEOUT_MS,
                             .verified = accepted};
}
st2_timing st_ref_link_timing(void)
{
    return (st2_timing){ST_LINK_HEARTBEAT_MS, ST_LINK_MAX_AIRTIME_MS, ST_LINK_RETRY_MS,
                        ST_LINK_OPERATION_MS, ST_LINK_ATTEMPTS};
}
bool st_ref_vdda_mv(uint16_t cal, uint32_t factory, uint16_t raw, uint32_t *out)
{
    if (!out || !cal || cal >= 4095 || !raw || raw >= 4095 || (factory != 3000 && factory != 3300))
        return false;
    uint32_t mv = ((uint32_t)cal * factory + raw / 2u) / raw;
    if (mv < 1800 || mv > 3600)
        return false;
    *out = mv;
    return true;
}
bool st_ref_rate_ok(uint32_t edges, uint64_t elapsed)
{
    if (elapsed < 250000 || elapsed > 2000000 || edges > 5000)
        return false;
    uint64_t observed = (uint64_t)edges * 1000000u;
    /* +/-2% sanity window around CLK/2072, including IRQ window quantization.
     * Both clocks share HSE: this verifies conversion cadence, not crystal accuracy. */
    uint64_t expected = (uint64_t)ST_ADC_RATE_MILLIHZ * elapsed;
    return observed * 1000u >= expected * 98u / 100u &&
           observed * 1000u <= expected * 102u / 100u;
}
CardCalibrationProfile Sensor_GetCardProfile(void)
{
    st_ads_config adc = st_ref_ads_config(true);
    CardCalibrationProfile sensor;
    sensor.binding = (st_cal_binding){.card_managed = true,
                                      .profile_id = 1,
                                      .adc_model = 1220,
                                      .input_mux = 3,
                                      .power_mode = 2,
                                      .filter_id = 1,
                                      .wire_count = 4,
                                      .gain0 = adc.gain,
                                      .pga_bypass = adc.pga_bypass,
                                      .adc_clock_hz = ST_REF_ADC_HZ,
                                      .rate_millihz = ST_REF_ADC_RATE_MILLIHZ,
                                      .reference_uv = ST_ADC_REFERENCE_UV,
                                      .excitation_nominal_uv = ST_REF_BRIDGE_UV};
    /* The measured spread of both windows sets the minimum useful span. */
    sensor.policy = (st_cal_policy){256, ST_ZERO_MAX_SPAN_COUNTS, 1, 100000, 5000000, 180000000};
    return sensor;
}
bool st_ref_prepare_start(st_logger *l, st2_cal_port cal, uint32_t epoch, bool source_confirmed,
                          bool have_card_calibration)
{
    if (!l || !source_confirmed || !epoch || l->state != ST_IDLE || l->inflight ||
        atomic_load(&l->capture_enabled) || (cal.locked && cal.locked(cal.ctx)))
        return false;
    /* The board has now confirmed the source. The real calibration callback
     * validates this flag before applying the saved coefficients to the logger. */
    l->config.boot_epoch = epoch;
    l->config.clock_verified = true;
    if (cal.prepare_start && !cal.prepare_start(cal.ctx))
        return false;
    if (!have_card_calibration)
        l->config.calibration_valid = false;
    return true;
}
