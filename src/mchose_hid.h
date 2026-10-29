#ifndef MCHOSE_HID_H
#define MCHOSE_HID_H

#include <stdint.h>
#include <stdbool.h>

#define MCHOSE_VID 0x3837

typedef struct {
    int fd;
    char hidraw_path[256];
    char product_name[128];
    uint16_t vid;
    uint16_t pid;
    bool permission_denied;
    char last_error[256];
} MchoseDevice;

typedef struct {
    uint16_t vid;
    uint16_t pid;
    uint8_t connect_mode;   /* 0 = Wired (USB), 1 = 2.4G Wireless */
    uint8_t battery_level;  /* 0 - 100 % */
    uint8_t charge_status;  /* 1 = Charging, 0 = Discharging */
    char mouse_fw[32];
    char receiver_fw[32];
} MchoseStatus;

typedef struct {
    uint8_t profile_index;     /* 0, 1, 2 (Perfil 1, 2, 3) */
    uint8_t usb_dpi_index;     /* 0..5 */
    uint8_t g_dpi_index;       /* 0..5 */
    uint8_t usb_rate_index;    /* 0=125, 1=500, 2=1000, 3=2000, 4=4000, 5=8000 Hz */
    uint8_t g_rate_index;      /* 0=125, 1=500, 2=1000, 3=2000, 4=4000, 5=8000 Hz */
    uint16_t dpi[6];           /* X / Principal DPI stages (50..42000) */
    uint16_t dpi_y[6];         /* Y DPI stages (50..42000) */
    uint8_t dpi_sum;           /* Active stages count: 1..6 */
    bool independent_xy;       /* true if val == 0, false if val == 255 */
    uint8_t sensor_raw;        /* Raw sensor byte */
    uint8_t lod;               /* 0 = 0.7mm, 1 = 1mm, 2 = 2mm */
    bool ripple;               /* Control de ondulação */
    bool angle_snap;           /* Correção linear (Angle Snapping) */
    bool motion_sync;          /* Motion Sync */
    uint8_t game_mode;         /* 0 = Normal, 1 = E-sports, 2 = 20000 FPS */
    uint8_t key_debounce;      /* ms (0..30) */
    uint8_t sleep_time;        /* 0 = Off, 1=10s, 2=30s, 3=1m, 4=5m, 5=10m, 6=30m */
    int8_t rotate_val;         /* Angle rotation in 4-deg units (-7..+7 => -28..+28 deg) */
    uint8_t button_type[6];    /* Button 1..6 types */
    uint8_t button_index[6];   /* Button 1..6 indices */
    uint32_t button_value[6];  /* Button 1..6 24-bit values */
} MchoseConfig;

/* Discovery & Connection */
bool mchose_find_device(MchoseDevice *dev);
bool mchose_open(MchoseDevice *dev);
void mchose_close(MchoseDevice *dev);

/* Read operations */
bool mchose_read_status(MchoseDevice *dev, MchoseStatus *status);
bool mchose_read_config(MchoseDevice *dev, MchoseConfig *cfg);

/* Write operations */
bool mchose_set_dpi(MchoseDevice *dev, const MchoseConfig *cfg);
bool mchose_set_polling_rate(MchoseDevice *dev, uint8_t usb_rate_idx, uint8_t g_rate_idx, bool is_wireless);
bool mchose_set_sensor(MchoseDevice *dev, const MchoseConfig *cfg, bool update_angle);
bool mchose_set_debounce(MchoseDevice *dev, uint8_t debounce_ms);
bool mchose_set_sleep(MchoseDevice *dev, uint8_t sleep_code);
bool mchose_set_button(MchoseDevice *dev, uint8_t btn_idx, uint8_t btn_type, uint32_t btn_value);
bool mchose_set_profile(MchoseDevice *dev, uint8_t profile_idx);
bool mchose_factory_reset(MchoseDevice *dev);

/* Local persistent config (~/.config/mchose-a7/config.ini) */
bool mchose_save_local_config(const MchoseConfig *cfg);
bool mchose_load_local_config(MchoseConfig *cfg);
bool mchose_apply_full_config(MchoseDevice *dev, const MchoseConfig *cfg, bool is_wireless);

#endif /* MCHOSE_HID_H */
