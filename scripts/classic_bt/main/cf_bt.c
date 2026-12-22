// CrossFade: the thin layer between the firmware and Bluedroid's A2DP source / AVRCP. See cf_bt.h.

#include "cf_bt.h"

#include <string.h>

#include "esp_a2dp_api.h"
#include "esp_avrc_api.h"
#include "esp_bt.h"
#include "esp_bt_defs.h"
#include "esp_bt_device.h"
#include "esp_bt_main.h"
#include "esp_gap_bt_api.h"

static cf_bt_callback_t s_cb;
static const char* s_step = "";
static bool s_running;
static uint8_t s_tl;  // AVRCP transaction label

static void emit(const cf_bt_event_t* ev) {
  const cf_bt_callback_t cb = s_cb;
  if (cb) cb(ev);
}

static void emit_simple(uint8_t type, uint8_t ok, uint32_t code) {
  cf_bt_event_t ev = {.type = type, .ok = ok, .code = code};
  emit(&ev);
}

static uint8_t next_tl(void) {
  s_tl = (uint8_t)((s_tl + 1) & 0x0F);
  return s_tl;
}

static void copy_name(char* out, size_t cap, const uint8_t* s, size_t len) {
  size_t n = 0;
  while (n < len && n + 1 < cap && s[n]) {
    out[n] = (char)s[n];
    n++;
  }
  // Not in the middle of a UTF-8 character.
  if (n < len && s[n]) {
    while (n > 0 && (s[n] & 0xC0) == 0x80) n--;
  }
  out[n] = 0;
}

static void on_found(const esp_bt_gap_cb_param_t* p) {
  cf_bt_event_t ev = {.type = CF_BT_EV_FOUND, .rssi = -127};
  memcpy(ev.addr, p->disc_res.bda, 6);
  uint8_t* eir = NULL;
  for (int i = 0; i < p->disc_res.num_prop; i++) {
    const esp_bt_gap_dev_prop_t* prop = &p->disc_res.prop[i];
    if (!prop->val) continue;
    switch (prop->type) {
      case ESP_BT_GAP_DEV_PROP_COD:
        memcpy(&ev.cod, prop->val, sizeof(ev.cod));
        break;
      case ESP_BT_GAP_DEV_PROP_RSSI:
        ev.rssi = *(const int8_t*)prop->val;
        break;
      case ESP_BT_GAP_DEV_PROP_BDNAME:
        copy_name(ev.name, sizeof(ev.name), prop->val, (size_t)prop->len);
        break;
      case ESP_BT_GAP_DEV_PROP_EIR:
        eir = prop->val;
        break;
    }
  }
  // Speakers and headphones: the audio / video major class or the rendering service (as ESP-IDF's example filters).
  if (!esp_bt_gap_is_valid_cod(ev.cod)) return;
  const bool rendering = (esp_bt_gap_get_cod_srvc(ev.cod) & ESP_BT_COD_SRVC_RENDERING) != 0;
  if (!rendering && esp_bt_gap_get_cod_major_dev(ev.cod) != ESP_BT_COD_MAJOR_DEV_AV) return;
  if (!ev.name[0] && eir) {
    uint8_t len = 0;
    const uint8_t* n = esp_bt_gap_resolve_eir_data(eir, ESP_BT_EIR_TYPE_CMPL_LOCAL_NAME, &len);
    if (!n) n = esp_bt_gap_resolve_eir_data(eir, ESP_BT_EIR_TYPE_SHORT_LOCAL_NAME, &len);
    if (n) copy_name(ev.name, sizeof(ev.name), n, len);
  }
  emit(&ev);
}

static void gap_cb(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t* p) {
  switch (event) {
    case ESP_BT_GAP_DISC_RES_EVT:
      on_found(p);
      break;
    case ESP_BT_GAP_DISC_STATE_CHANGED_EVT:
      emit_simple(CF_BT_EV_SCAN, p->disc_st_chg.state == ESP_BT_GAP_DISCOVERY_STARTED, 0);
      break;
    case ESP_BT_GAP_AUTH_CMPL_EVT: {
      cf_bt_event_t ev = {.type = CF_BT_EV_AUTH,
                          .ok = p->auth_cmpl.stat == ESP_BT_STATUS_SUCCESS,
                          .code = (uint32_t)p->auth_cmpl.stat};
      memcpy(ev.addr, p->auth_cmpl.bda, 6);
      copy_name(ev.name, sizeof(ev.name), p->auth_cmpl.device_name, sizeof(p->auth_cmpl.device_name));
      emit(&ev);
      break;
    }
    case ESP_BT_GAP_PIN_REQ_EVT: {
      // Devices from before Bluetooth 2.1: the usual fixed code of headphones and speakers.
      esp_bt_pin_code_t pin = {'0', '0', '0', '0'};
      if (p->pin_req.min_16_digit) memset(pin, '0', sizeof(pin));
      esp_bt_gap_pin_reply(p->pin_req.bda, true, p->pin_req.min_16_digit ? 16 : 4, pin);
      break;
    }
    case ESP_BT_GAP_CFM_REQ_EVT:
      esp_bt_gap_ssp_confirm_reply(p->cfm_req.bda, true);
      break;
    case ESP_BT_GAP_KEY_REQ_EVT: {
      cf_bt_event_t ev = {.type = CF_BT_EV_PASSKEY};
      memcpy(ev.addr, p->key_req.bda, 6);
      esp_bt_gap_ssp_passkey_reply(p->key_req.bda, false, 0);
      emit(&ev);
      break;
    }
    case ESP_BT_GAP_READ_REMOTE_NAME_EVT:
      {
        cf_bt_event_t ev = {.type = CF_BT_EV_NAME, .ok = p->read_rmt_name.stat == ESP_BT_STATUS_SUCCESS};
        memcpy(ev.addr, p->read_rmt_name.bda, 6);
        if (ev.ok) copy_name(ev.name, sizeof(ev.name), p->read_rmt_name.rmt_name, sizeof(p->read_rmt_name.rmt_name));
        emit(&ev);
      }
      break;
    default:
      break;
  }
}

static void sbc_from(cf_bt_sbc_t* out, const esp_a2d_cie_sbc_t* in) {
  out->rates = in->samp_freq;
  out->modes = in->ch_mode;
  out->blocks = in->block_len;
  out->subbands = in->num_subbands;
  out->alloc = in->alloc_mthd;
  out->minBitpool = in->min_bitpool;
  out->maxBitpool = in->max_bitpool;
}

static void sbc_to(esp_a2d_mcc_t* out, const cf_bt_sbc_t* in) {
  memset(out, 0, sizeof(*out));
  out->type = ESP_A2D_MCT_SBC;
  out->cie.sbc_info.samp_freq = in->rates;
  out->cie.sbc_info.ch_mode = in->modes;
  out->cie.sbc_info.block_len = in->blocks;
  out->cie.sbc_info.num_subbands = in->subbands;
  out->cie.sbc_info.alloc_mthd = in->alloc;
  out->cie.sbc_info.min_bitpool = in->minBitpool;
  out->cie.sbc_info.max_bitpool = in->maxBitpool;
}

static void a2d_cb(esp_a2d_cb_event_t event, esp_a2d_cb_param_t* p) {
  switch (event) {
    case ESP_A2D_PROF_STATE_EVT:
      if (p->a2d_prof_stat.init_state == ESP_A2D_INIT_SUCCESS) {
        // What the reader sends: 48 kHz only (every A2DP sink takes it, and the player runs at 48 kHz anyway),
        // stereo, the longest frames.
        const cf_bt_sbc_t caps = {.rates = ESP_A2D_SBC_CIE_SF_48K,
                                  .modes = ESP_A2D_SBC_CIE_CH_MODE_JOINT_STEREO | ESP_A2D_SBC_CIE_CH_MODE_STEREO,
                                  .blocks = ESP_A2D_SBC_CIE_BLOCK_LEN_16,
                                  .subbands = ESP_A2D_SBC_CIE_NUM_SUBBANDS_8,
                                  .alloc = ESP_A2D_SBC_CIE_ALLOC_MTHD_LOUDNESS,
                                  .minBitpool = 2,
                                  .maxBitpool = 53};
        esp_a2d_mcc_t mcc;
        sbc_to(&mcc, &caps);
        if (esp_a2d_source_register_stream_endpoint(0, &mcc) != ESP_OK) emit_simple(CF_BT_EV_READY, 0, 1);
      }
      break;
    case ESP_A2D_SEP_REG_STATE_EVT:
      emit_simple(CF_BT_EV_READY, p->a2d_sep_reg_stat.reg_state == ESP_A2D_SEP_REG_SUCCESS,
                  (uint32_t)p->a2d_sep_reg_stat.reg_state);
      break;
    case ESP_A2D_CONNECTION_STATE_EVT: {
      cf_bt_event_t ev = {.type = CF_BT_EV_LINK,
                          .ok = (uint8_t)p->conn_stat.state,
                          .handle = p->conn_stat.conn_hdl,
                          .mtu = p->conn_stat.audio_mtu,
                          .code = p->conn_stat.state == ESP_A2D_CONNECTION_STATE_DISCONNECTED &&
                                  p->conn_stat.disc_rsn == ESP_A2D_DISC_RSN_ABNORMAL};
      memcpy(ev.addr, p->conn_stat.remote_bda, 6);
      emit(&ev);
      break;
    }
    case ESP_A2D_AUDIO_CFG_EVT: {
      cf_bt_event_t ev = {.type = CF_BT_EV_CONFIG, .handle = p->audio_cfg.conn_hdl};
      if (p->audio_cfg.mcc.type == ESP_A2D_MCT_SBC) sbc_from(&ev.sbc, &p->audio_cfg.mcc.cie.sbc_info);
      ev.ok = p->audio_cfg.mcc.type == ESP_A2D_MCT_SBC;
      emit(&ev);
      break;
    }
    case ESP_A2D_SRC_SET_PREF_MCC_EVT:
      emit_simple(CF_BT_EV_CONFIG_REPLY, p->a2d_set_pref_mcc_stat.set_status == ESP_BT_STATUS_SUCCESS,
                  (uint32_t)p->a2d_set_pref_mcc_stat.set_status);
      break;
    case ESP_A2D_MEDIA_CTRL_ACK_EVT:
      emit_simple(CF_BT_EV_CTRL, p->media_ctrl_stat.status == ESP_A2D_MEDIA_CTRL_ACK_SUCCESS,
                  (uint32_t)p->media_ctrl_stat.cmd);
      break;
    case ESP_A2D_AUDIO_STATE_EVT:
      emit_simple(CF_BT_EV_AUDIO, p->audio_stat.state == ESP_A2D_AUDIO_STATE_STARTED, 0);
      break;
    case ESP_A2D_REPORT_SNK_DELAY_VALUE_EVT:
      emit_simple(CF_BT_EV_DELAY, 1, p->a2d_report_delay_value_stat.delay_value);
      break;
    default:
      break;
  }
}

static void ask_volume(void) {
  esp_avrc_ct_send_register_notification_cmd(next_tl(), ESP_AVRC_RN_VOLUME_CHANGE, 0);
}

static void ct_cb(esp_avrc_ct_cb_event_t event, esp_avrc_ct_cb_param_t* p) {
  switch (event) {
    case ESP_AVRC_CT_CONNECTION_STATE_EVT:
      if (p->conn_stat.connected) esp_avrc_ct_send_get_rn_capabilities_cmd(next_tl());
      emit_simple(CF_BT_EV_CONTROL, p->conn_stat.connected, 0);
      break;
    case ESP_AVRC_CT_GET_RN_CAPABILITIES_RSP_EVT:
      if (esp_avrc_rn_evt_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_TEST, &p->get_rn_caps_rsp.evt_set,
                                             ESP_AVRC_RN_VOLUME_CHANGE))
        ask_volume();
      break;
    case ESP_AVRC_CT_CHANGE_NOTIFY_EVT:
      if (p->change_ntf.event_id == ESP_AVRC_RN_VOLUME_CHANGE) {
        emit_simple(CF_BT_EV_VOLUME, 1, p->change_ntf.event_parameter.volume & 0x7F);
        ask_volume();
      }
      break;
    case ESP_AVRC_CT_SET_ABSOLUTE_VOLUME_RSP_EVT:
      emit_simple(CF_BT_EV_VOLUME_SET, 1, p->set_volume_rsp.volume & 0x7F);
      break;
    default:
      break;
  }
}

static void tg_cb(esp_avrc_tg_cb_event_t event, esp_avrc_tg_cb_param_t* p) {
  switch (event) {
    case ESP_AVRC_TG_PROF_STATE_EVT:
      // The keys of a headset the reader answers.
      if (p->avrc_tg_init_stat.state == ESP_AVRC_INIT_SUCCESS) {
        static const uint8_t keys[] = {ESP_AVRC_PT_CMD_PLAY, ESP_AVRC_PT_CMD_PAUSE, ESP_AVRC_PT_CMD_STOP,
                                       ESP_AVRC_PT_CMD_FORWARD, ESP_AVRC_PT_CMD_BACKWARD};
        esp_avrc_psth_bit_mask_t set;
        memset(&set, 0, sizeof(set));
        for (size_t i = 0; i < sizeof(keys); i++)
          esp_avrc_psth_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_SET, &set, (esp_avrc_pt_cmd_t)keys[i]);
        esp_avrc_tg_set_psth_cmd_filter(ESP_AVRC_PSTH_FILTER_SUPPORTED_CMD, &set);
      }
      break;
    case ESP_AVRC_TG_PASSTHROUGH_CMD_EVT:
      if (p->psth_cmd.key_state == ESP_AVRC_PT_CMD_STATE_PRESSED) emit_simple(CF_BT_EV_KEY, 1, p->psth_cmd.key_code);
      break;
    default:
      break;
  }
}

#define STEP(name, call)      \
  do {                        \
    s_step = name;            \
    const esp_err_t e = call; \
    if (e != ESP_OK) {        \
      cf_bt_stop();           \
      return e;               \
    }                         \
  } while (0)

int cf_bt_start(const char* localName, cf_bt_callback_t cb) {
  if (s_running) return 0;
  s_cb = cb;
  esp_bt_controller_config_t c = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
  STEP("controller init", esp_bt_controller_init(&c));
  STEP("controller enable", esp_bt_controller_enable(ESP_BT_MODE_CLASSIC_BT));
  esp_bluedroid_config_t b = BT_BLUEDROID_INIT_CONFIG_DEFAULT();
  STEP("host init", esp_bluedroid_init_with_cfg(&b));
  STEP("host enable", esp_bluedroid_enable());
  STEP("gap callback", esp_bt_gap_register_callback(gap_cb));
  STEP("name", esp_bt_gap_set_device_name(localName));
  // No screen and no keys as far as pairing goes ("Just Works"): what headphones and speakers do.
  esp_bt_io_cap_t io = ESP_BT_IO_CAP_NONE;
  STEP("pairing", esp_bt_gap_set_security_param(ESP_BT_SP_IOCAP_MODE, &io, sizeof(uint8_t)));
  esp_bt_pin_code_t none = {0};
  STEP("pin", esp_bt_gap_set_pin(ESP_BT_PIN_TYPE_VARIABLE, 0, none));
  // AVRCP before A2DP, as the stack asks.
  STEP("remote control callback", esp_avrc_ct_register_callback(ct_cb));
  STEP("remote control", esp_avrc_ct_init());
  STEP("remote control target callback", esp_avrc_tg_register_callback(tg_cb));
  STEP("remote control target", esp_avrc_tg_init());
  STEP("audio callback", esp_a2d_register_callback(a2d_cb));
  STEP("audio source", esp_a2d_source_init());
  // Paired headphones may connect by themselves when they are switched on; nobody new can find the reader.
  STEP("scan mode", esp_bt_gap_set_scan_mode(ESP_BT_CONNECTABLE, ESP_BT_NON_DISCOVERABLE));
  s_step = "";
  s_running = true;
  return 0;
}

const char* cf_bt_failed_step(void) { return s_step; }

int cf_bt_running(void) { return s_running; }

void cf_bt_stop(void) {
  s_cb = NULL;
  s_running = false;
  // The host's shutdown takes the profiles down with it.
  if (esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_ENABLED) esp_bluedroid_disable();
  if (esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_INITIALIZED) esp_bluedroid_deinit();
  if (esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_ENABLED) esp_bt_controller_disable();
  if (esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_INITED) esp_bt_controller_deinit();
}

int cf_bt_search(int seconds) {
  int units = (seconds * 100 + 127) / 128;  // 1.28 s each
  if (units < ESP_BT_GAP_MIN_INQ_LEN) units = ESP_BT_GAP_MIN_INQ_LEN;
  if (units > ESP_BT_GAP_MAX_INQ_LEN) units = ESP_BT_GAP_MAX_INQ_LEN;
  return esp_bt_gap_start_discovery(ESP_BT_INQ_MODE_GENERAL_INQUIRY, (uint8_t)units, 0);
}

int cf_bt_search_stop(void) { return esp_bt_gap_cancel_discovery(); }

int cf_bt_connect(const uint8_t addr[6]) {
  esp_bd_addr_t a;
  memcpy(a, addr, 6);
  return esp_a2d_source_connect(a);
}

int cf_bt_disconnect(const uint8_t addr[6]) {
  esp_bd_addr_t a;
  memcpy(a, addr, 6);
  return esp_a2d_source_disconnect(a);
}

int cf_bt_ask_name(const uint8_t addr[6]) {
  esp_bd_addr_t a;
  memcpy(a, addr, 6);
  return esp_bt_gap_read_remote_name(a);
}

int cf_bt_configure(uint16_t handle, const cf_bt_sbc_t* one) {
  esp_a2d_mcc_t mcc;
  sbc_to(&mcc, one);
  return esp_a2d_source_set_pref_mcc(handle, &mcc);
}

int cf_bt_media(int ctrl) { return esp_a2d_media_ctrl((esp_a2d_media_ctrl_t)ctrl); }

int cf_bt_volume(uint8_t v127) { return esp_avrc_ct_send_set_absolute_volume_cmd(next_tl(), v127 & 0x7F); }

int cf_bt_bonded(uint8_t (*addrs)[6], int max) {
  int n = esp_bt_gap_get_bond_device_num();
  if (n > max) n = max;
  if (n <= 0) return 0;
  return esp_bt_gap_get_bond_device_list(&n, addrs) == ESP_OK ? n : 0;
}

int cf_bt_unpair(const uint8_t addr[6]) {
  esp_bd_addr_t a;
  memcpy(a, addr, 6);
  return esp_bt_gap_remove_bond_device(a);
}

int cf_bt_send(uint16_t handle, const uint8_t* sbc, uint16_t octets, uint16_t frames, uint32_t timestamp) {
  if (!s_running) return -1;
  esp_a2d_audio_buff_t* b = esp_a2d_audio_buff_alloc(octets);
  if (!b) return 1;
  memcpy(b->data, sbc, octets);
  b->data_len = octets;
  b->number_frame = frames;
  b->timestamp = timestamp;
  const esp_err_t e = esp_a2d_source_audio_data_send(handle, b);
  if (e == ESP_OK) return 0;
  esp_a2d_audio_buff_free(b);
  return e == ESP_FAIL ? 1 : -1;
}
