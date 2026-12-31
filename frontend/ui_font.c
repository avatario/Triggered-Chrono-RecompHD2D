/* SPDX-FileCopyrightText: 2026 jerbanpls
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui_font.h"
#ifdef CT_UI_FONT
#include "ui_font_data.h"
#endif

const unsigned char *ui_font(size_t *size)
{
#ifdef CT_UI_FONT
    *size = sizeof ui_font_data;
    return ui_font_data;
#else
    *size = 0;
    return NULL;
#endif
}
