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
#include "gdkiosseat-private.h"

G_DEFINE_TYPE (GdkIOSSeat, gdk_ios_seat, GDK_TYPE_SEAT)

static void
gdk_ios_seat_constructed (GObject *object)
{
  GdkIOSSeat *self = GDK_IOS_SEAT (object);
  GdkSeat *seat = GDK_SEAT (self);
  GdkDisplay *display = gdk_seat_get_display (seat);

  G_OBJECT_CLASS (gdk_ios_seat_parent_class)->constructed (object);

  self->logical_pointer = g_object_new (GDK_TYPE_IOS_DEVICE,
                                        "name", "iOS Pointer",
                                        "source", GDK_SOURCE_MOUSE,
                                        "has-cursor", TRUE,
                                        "display", display,
                                        "seat", seat,
                                        NULL);
  self->logical_touchscreen = g_object_new (GDK_TYPE_IOS_DEVICE,
                                            "name", "iOS Touchscreen",
                                            "source", GDK_SOURCE_TOUCHSCREEN,
                                            "has-cursor", FALSE,
                                            "display", display,
                                            "seat", seat,
                                            NULL);
  self->logical_keyboard = g_object_new (GDK_TYPE_IOS_DEVICE,
                                         "name", "iOS Keyboard",
                                         "source", GDK_SOURCE_KEYBOARD,
                                         "has-cursor", FALSE,
                                         "display", display,
                                         "seat", seat,
                                         NULL);
}

static void
gdk_ios_seat_finalize (GObject *object)
{
  GdkIOSSeat *self = GDK_IOS_SEAT (object);

  g_clear_object (&self->logical_pointer);
  g_clear_object (&self->logical_touchscreen);
  g_clear_object (&self->logical_keyboard);

  G_OBJECT_CLASS (gdk_ios_seat_parent_class)->finalize (object);
}

static GdkSeatCapabilities
gdk_ios_seat_get_capabilities (GdkSeat *seat)
{
  return GDK_SEAT_CAPABILITY_POINTER |
         GDK_SEAT_CAPABILITY_TOUCH |
         GDK_SEAT_CAPABILITY_KEYBOARD;
}

static GdkGrabStatus
gdk_ios_seat_grab (GdkSeat *seat,
                   GdkSurface *surface)
{
  GdkIOSSeat *self = GDK_IOS_SEAT (seat);

  self->grabbed_surface = surface;

  return GDK_GRAB_SUCCESS;
}

static void
gdk_ios_seat_ungrab (GdkSeat *seat,
                     GdkSurface *surface)
{
  GdkIOSSeat *self = GDK_IOS_SEAT (seat);

  if (self->grabbed_surface == surface)
    self->grabbed_surface = NULL;
}

static GdkDevice *
gdk_ios_seat_get_logical_device (GdkSeat *seat,
                                 GdkSeatCapabilities capability)
{
  GdkIOSSeat *self = GDK_IOS_SEAT (seat);

  if (capability & GDK_SEAT_CAPABILITY_POINTER)
    return self->logical_pointer;
  if (capability & GDK_SEAT_CAPABILITY_TOUCH)
    return self->logical_touchscreen;
  if (capability & GDK_SEAT_CAPABILITY_KEYBOARD)
    return self->logical_keyboard;

  return NULL;
}

static GList *
gdk_ios_seat_get_devices (GdkSeat *seat,
                          GdkSeatCapabilities capabilities)
{
  GdkIOSSeat *self = GDK_IOS_SEAT (seat);
  GList *devices = NULL;

  if (capabilities & GDK_SEAT_CAPABILITY_POINTER)
    devices = g_list_prepend (devices, self->logical_pointer);
  if (capabilities & GDK_SEAT_CAPABILITY_TOUCH)
    devices = g_list_prepend (devices, self->logical_touchscreen);
  if (capabilities & GDK_SEAT_CAPABILITY_KEYBOARD)
    devices = g_list_prepend (devices, self->logical_keyboard);

  return g_list_reverse (devices);
}

static void
gdk_ios_seat_class_init (GdkIOSSeatClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GdkSeatClass *seat_class = GDK_SEAT_CLASS (klass);

  object_class->constructed = gdk_ios_seat_constructed;
  object_class->finalize = gdk_ios_seat_finalize;

  seat_class->get_capabilities = gdk_ios_seat_get_capabilities;
  seat_class->grab = gdk_ios_seat_grab;
  seat_class->ungrab = gdk_ios_seat_ungrab;
  seat_class->get_logical_device = gdk_ios_seat_get_logical_device;
  seat_class->get_devices = gdk_ios_seat_get_devices;
}

static void
gdk_ios_seat_init (GdkIOSSeat *self)
{
}

GdkIOSSeat *
_gdk_ios_seat_new (GdkDisplay *display)
{
  return g_object_new (GDK_TYPE_IOS_SEAT,
                       "display", display,
                       NULL);
}
