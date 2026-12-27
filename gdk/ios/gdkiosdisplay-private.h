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

#include "gdkdisplayprivate.h"
#include "gdkeventsprivate.h"

#include "gdkiosdisplay.h"
#include "gdkiosmonitor-private.h"
#include "gdkiosseat-private.h"
#include "gdkiossurface-private.h"

G_BEGIN_DECLS

struct _GdkIOSDisplay
{
  GdkDisplay parent_instance;

  GdkIOSMonitor *monitor;
  GListStore *monitors;
  GdkSeat *seat;
  GdkKeymap *keymap;
  GdkDevice *core_pointer;
  GdkDevice *core_keyboard;

  GList *toplevels; /* of GdkIOSSurface, most recent first */
  GList *popups;    /* of GdkIOSSurface, most recent first */

  guint32 next_serial;
};

struct _GdkIOSDisplayClass
{
  GdkDisplayClass parent_class;
};

GdkDisplay *_gdk_ios_display_open (const char *display_name);
GdkIOSDisplay *gdk_ios_display_get_instance (void);

void _gdk_ios_display_deliver_event (GdkIOSDisplay *self,
                                     GdkEvent *event);
GdkIOSSurface *_gdk_ios_display_surface_at (GdkIOSDisplay *self,
                                            double x,
                                            double y,
                                            double *local_x,
                                            double *local_y);
void _gdk_ios_display_bounds_changed (void);

G_END_DECLS
