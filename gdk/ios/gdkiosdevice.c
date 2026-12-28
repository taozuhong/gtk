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

#include "gdkiosdevice-private.h"
#include "gdkiosdisplay-private.h"
#include "gdkiosevents-private.h"

G_DEFINE_TYPE (GdkIOSDevice, gdk_ios_device, GDK_TYPE_DEVICE)

static void
gdk_ios_device_set_surface_cursor (GdkDevice *device,
                                   GdkSurface *surface,
                                   GdkCursor *cursor)
{
}

static GdkSurface *
gdk_ios_device_surface_at_position (GdkDevice *device,
                                    double *win_x,
                                    double *win_y,
                                    GdkModifierType *mask)
{
  GdkIOSDisplay *display = gdk_ios_display_get_instance ();
  GdkIOSSurface *surface;
  double root_x = 0;
  double root_y = 0;
  double local_x = 0;
  double local_y = 0;
  GdkModifierType state = 0;

  if (display == NULL)
    return NULL;

  _gdk_ios_events_get_pointer_state (&root_x, &root_y, &state);
  surface = _gdk_ios_display_surface_at (display, root_x, root_y,
                                         &local_x, &local_y);
  if (surface == NULL && display->toplevels != NULL)
    {
      surface = GDK_IOS_SURFACE (display->toplevels->data);
      local_x = root_x - GDK_SURFACE (surface)->x;
      local_y = root_y - GDK_SURFACE (surface)->y;
    }
  if (surface == NULL)
    return NULL;

  if (win_x)
    *win_x = local_x;
  if (win_y)
    *win_y = local_y;
  if (mask)
    *mask = state;

  return GDK_SURFACE (surface);
}

static void
gdk_ios_device_class_init (GdkIOSDeviceClass *klass)
{
  GdkDeviceClass *device_class = GDK_DEVICE_CLASS (klass);

  device_class->set_surface_cursor = gdk_ios_device_set_surface_cursor;
  device_class->surface_at_position = gdk_ios_device_surface_at_position;
}

static void
gdk_ios_device_init (GdkIOSDevice *self)
{
}
