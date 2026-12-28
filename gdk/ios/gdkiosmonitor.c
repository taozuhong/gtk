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

#include "config.h"

#include "gdkiosinit-private.h"
#include "gdkiosmonitor-private.h"

G_DEFINE_TYPE (GdkIOSMonitor, gdk_ios_monitor, GDK_TYPE_MONITOR)

static void
gdk_ios_monitor_class_init (GdkIOSMonitorClass *klass)
{
}

static void
gdk_ios_monitor_init (GdkIOSMonitor *self)
{
}

void
_gdk_ios_monitor_update (GdkIOSMonitor *self)
{
  int width = 0;
  int height = 0;

  _gdk_ios_shell_get_bounds (&width, &height);

  GdkRectangle geometry = { 0, 0, width, height };
  gdk_monitor_set_geometry (GDK_MONITOR (self), &geometry);
  gdk_monitor_set_scale (GDK_MONITOR (self), _gdk_ios_shell_get_scale ());
  gdk_monitor_set_refresh_rate (GDK_MONITOR (self),
                                _gdk_ios_shell_get_refresh_milli_hz ());
  gdk_monitor_set_connector (GDK_MONITOR (self), "ios-0");
  gdk_monitor_set_model (GDK_MONITOR (self), "iOS display");
  gdk_monitor_set_manufacturer (GDK_MONITOR (self), "Apple");
  gdk_monitor_set_subpixel_layout (GDK_MONITOR (self), GDK_SUBPIXEL_LAYOUT_NONE);
}

GdkIOSMonitor *
_gdk_ios_monitor_new (GdkDisplay *display)
{
  GdkIOSMonitor *self = g_object_new (GDK_TYPE_IOS_MONITOR,
                                      "display", display,
                                      NULL);

  _gdk_ios_monitor_update (self);

  return self;
}
