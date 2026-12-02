#ifndef RAPOO_UI_H
#define RAPOO_UI_H

#include <gtk/gtk.h>
#include <stdbool.h>
#include "rapoo_hid.h"

typedef void (*RapooVoidCallback)(gpointer user_data);
typedef bool (*HzActiveCheckFn)(gpointer user_data);

/* Loads an asset PNG from ./assets, <exe_dir>/assets, or /usr/local/share/... */
GdkPixbuf *app_load_asset_pixbuf(const char *filename, int max_w, int max_h);

/* Reusable Polling Rate (Hz) Meter tab widget */
GtkWidget *app_create_hz_meter_page(HzActiveCheckFn is_active_fn, gpointer user_data);

/* Builds the complete Rapoo MT760 configuration page */
GtkWidget *rapoo_ui_create_page(GtkWindow *parent_window,
                                 RapooVoidCallback on_back_home,
                                 RapooVoidCallback on_fix_udev,
                                 RapooVoidCallback on_state_changed,
                                 gpointer cb_data);

/* Refreshes Rapoo device connection, status, config, and UI */
void rapoo_ui_refresh(void);

/* Query current state for Homepage card */
bool rapoo_ui_is_connected(void);
bool rapoo_ui_has_permission_denied(void);
bool rapoo_ui_get_battery(uint8_t *level, bool *charging);
void rapoo_ui_get_summary(char *conn_buf, size_t conn_sz,
                          char *bat_buf, size_t bat_sz,
                          char *sub_buf, size_t sub_sz);
void rapoo_ui_cleanup(void);

#endif /* RAPOO_UI_H */
