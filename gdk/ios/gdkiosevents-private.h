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

#include "gdkiossurface-private.h"

G_BEGIN_DECLS

void _gdk_ios_events_set_modifiers (GdkModifierType state);
void _gdk_ios_events_get_pointer_state (double *x,
                                        double *y,
                                        GdkModifierType *state);
void _gdk_ios_events_forget_surface (GdkIOSSurface *surface);

void _gdk_ios_events_deliver_motion (double x,
                                     double y);
void _gdk_ios_events_deliver_button (GdkEventType type,
                                     guint button,
                                     double x,
                                     double y);
void _gdk_ios_events_deliver_scroll (double dx,
                                     double dy,
                                     gboolean is_stop,
                                     gboolean zoom);
void _gdk_ios_events_deliver_key (GdkEventType type,
                                  guint keycode,
                                  guint keyval,
                                  GdkModifierType state);

G_END_DECLS
