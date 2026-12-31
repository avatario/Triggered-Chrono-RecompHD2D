/* SPDX-FileCopyrightText: 2026 jerbanpls
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * port: the interface's built-in font (third_party/fonts, SIL OFL), NULL in
 * a build without it. */
#ifndef CT_UI_FONT_H
#define CT_UI_FONT_H
#include <stddef.h>
const unsigned char *ui_font(size_t *size);
#endif
