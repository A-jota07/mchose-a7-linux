#ifndef RAPOO_HID_H
#define RAPOO_HID_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define RAPOO_VID               0x24AE
#define RAPOO_MAX_DPI_STAGES    7
#define RAPOO_DPI_MIN           50
#define RAPOO_DPI_MAX           4000
#define RAPOO_DPI_STEP          50
#define RAPOO_NUM_BUTTONS       11
#define RAPOO_MAX_MACROS        16
#define RAPOO_MAX_MACRO_STEPS   32
#define RAPOO_MAX_COMPUTERS     6

typedef enum {
    RAPOO_CAT_BASIC = 0,
    RAPOO_CAT_EXTENDED,
    RAPOO_CAT_KEYBOARD,
    RAPOO_CAT_COMBINATION,
    RAPOO_CAT_MACRO
} RapooFuncCategory;

typedef struct {
    int fd;
    char hidraw_path[256];
    char product_name[128];
    char model_name[64];
    uint16_t vid;
    uint16_t pid;
    bool is_wireless;
    bool permission_denied;
    char last_error[256];
} RapooDevice;

typedef struct {
    uint16_t vid;
    uint16_t pid;
    bool is_wireless;
    uint8_t battery_level;   /* 0..100 */
    uint8_t charge_status;   /* 0=unknown, 1=discharging, 2=charging */
    char mouse_fw[32];
    char dongle_fw[32];
} RapooStatus;

typedef struct {
    uint16_t func_index;     /* Rapoo funcIndex (0=Disable, 9=Left, ..., 29=Key, 42=Macro) */
    uint8_t mod_mask;        /* bit0=LCtrl, bit1=LShift, bit2=LAlt, bit3=LWin */
    uint8_t hid_key;         /* USB HID keyboard usage code */
    uint8_t macro_idx;       /* 0..RAPOO_MAX_MACROS-1 when func_index == 42 */
    uint8_t raw[4];          /* Exact 4 bytes written to flash 0x0600 + slot*4 */
} RapooButtonMapping;

typedef struct {
    uint8_t is_press;        /* 1=down, 0=up */
    uint8_t is_mouse;        /* 0=keyboard HID usage, 1=mouse (0xF0=L,0xF1=R,0xF2=M) */
    uint8_t hid_code;        /* USB HID usage or 0xF0..0xF2 */
    uint16_t delay_ms;       /* Delay after event in ms */
} RapooMacroStep;

typedef struct {
    char name[48];
    uint8_t repeat_mode;     /* 1=once, 2=count, 3=while held */
    uint16_t repeat_count;
    int num_steps;
    RapooMacroStep steps[RAPOO_MAX_MACRO_STEPS];
} RapooMacro;

typedef struct {
    uint16_t dpi[RAPOO_MAX_DPI_STAGES];
    bool dpi_enabled[RAPOO_MAX_DPI_STAGES];
    uint8_t current_dpi_index;  /* 0..6 */
    uint16_t polling_rate_hz;   /* 125, 250, 500, 1000 */
    uint8_t rate_reserved[3];   /* preserved bytes at flash 0x0631..0x0633 */
    uint8_t dpi_idx_reserved[3];/* preserved bytes at flash 0x0649..0x064b */
    RapooButtonMapping buttons[RAPOO_NUM_BUTTONS]; /* Indexed by flash slot 0..10 */
    int num_macros;
    RapooMacro macros[RAPOO_MAX_MACROS];
} RapooConfig;

typedef struct {
    int slot;                /* Flash slot 0..10 (addr = 0x0600 + slot*4) */
    uint8_t key_id;          /* JSON key id (0, 2, 1, 13, 5, 7, 8, 142, 143, 11, 12) */
    const char *label;       /* Button label shown in grid */
    uint16_t default_func;   /* Factory default funcIndex */
} RapooButtonDef;

typedef struct {
    uint16_t func_index;
    const char *label;
    RapooFuncCategory category;
} RapooFuncDef;

typedef struct {
    uint8_t hid_code;
    const char *label;
} RapooKeyDef;

typedef struct {
    uint32_t current_rf;
    uint32_t rf_list[RAPOO_MAX_COMPUTERS];
    bool slot_valid[RAPOO_MAX_COMPUTERS];
    int current_slot; /* 0..5, or -1 if unknown */
    int order[RAPOO_MAX_COMPUTERS];
    int order_count;
} RapooCrossInfo;

/* Metadata tables */
const RapooButtonDef *rapoo_get_button_defs(int *count);
const RapooFuncDef *rapoo_get_func_defs(int *count);
const RapooKeyDef *rapoo_get_key_defs(int *count);
const char *rapoo_func_label(const RapooButtonMapping *m, char *buf, size_t buf_sz);

/* Encoding helpers */
void rapoo_encode_mapping(RapooButtonMapping *m);
void rapoo_decode_mapping(const uint8_t raw[4], RapooButtonMapping *m);
void rapoo_config_defaults(RapooConfig *cfg);

/* Discovery & connection */
bool rapoo_find_device(RapooDevice *dev);
bool rapoo_open(RapooDevice *dev);
void rapoo_close(RapooDevice *dev);

/* Read / Write operations */
bool rapoo_read_status(RapooDevice *dev, RapooStatus *status);
bool rapoo_read_config(RapooDevice *dev, RapooConfig *cfg);
bool rapoo_set_dpi(RapooDevice *dev, const RapooConfig *cfg);
bool rapoo_set_polling_rate(RapooDevice *dev, RapooConfig *cfg, uint16_t hz);
bool rapoo_set_button(RapooDevice *dev, int slot, const RapooButtonMapping *m);
bool rapoo_upload_macro(RapooDevice *dev, int macro_idx, const RapooMacro *macro);
bool rapoo_factory_reset(RapooDevice *dev, RapooConfig *cfg);

/* M+ Cross-Computer switching */
bool rapoo_read_cross_info(RapooDevice *dev, RapooCrossInfo *info);
bool rapoo_switch_computer(RapooDevice *dev, int target_slot, uint16_t screen_w, uint16_t screen_h);
bool rapoo_write_computer_order(RapooDevice *dev, const int *order, int count);
bool rapoo_delete_computer_slot(RapooDevice *dev, int slot);

/* Local persistent config (~/.config/mchose-a7/rapoo_config.ini) */
bool rapoo_save_local_config(const RapooConfig *cfg);
bool rapoo_load_local_config(RapooConfig *cfg);

#endif /* RAPOO_HID_H */
