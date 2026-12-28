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

#include "gdksurfaceprivate.h"

#include "gdkiossurface.h"

G_BEGIN_DECLS

struct _GdkIOSSurface
{
  GdkSurface parent_instance;

  gpointer layer;      /* CALayer* of the container view, owned (__bridge_retained) */
  gpointer view;       /* container UIView*, owned (__bridge_retained) */
  gpointer image_view; /* UIImageView* used by the Cairo context, owned */
  gpointer metal_view; /* Metal-backed UIView created lazily, owned */
  double scale;
};

struct _GdkIOSSurfaceClass
{
  GdkSurfaceClass parent_class;
};

void _gdk_ios_surface_attach_layer (GdkIOSSurface *self);
void _gdk_ios_surface_detach_layer (GdkIOSSurface *self);
void _gdk_ios_surface_apply_frame (GdkIOSSurface *self,
                                   int x,
                                   int y,
                                   int width,
                                   int height);

#ifdef GDK_RENDERING_VULKAN
gpointer _gdk_ios_surface_get_metal_layer (GdkIOSSurface *self);
void _gdk_ios_surface_update_metal_layer (GdkIOSSurface *self,
                                          int width,
                                          int height,
                                          double scale);
#endif

G_END_DECLS
