/*
 * Copyright (c) 2026 The GTK Team
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library. If not, see <http://www.gnu.org/licenses/>.
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */

#pragma once

#include "gdkiosinit.h"

#include "gdkiossurface-private.h"

G_BEGIN_DECLS

void _gdk_ios_init_bootstrap_environment (void);
void _gdk_ios_init_invoke_main (void);
int _gdk_ios_run_ui_application (int argc, char **argv);

gboolean _gdk_ios_shell_is_ready (void);
gpointer _gdk_ios_shell_get_root_view (void);
double _gdk_ios_shell_get_scale (void);
void _gdk_ios_shell_get_bounds (int *width, int *height);
int _gdk_ios_shell_get_refresh_milli_hz (void);
void _gdk_ios_shell_forget_surface (GdkIOSSurface *surface);

G_END_DECLS
