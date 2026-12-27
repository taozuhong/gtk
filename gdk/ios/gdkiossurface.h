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

#if !defined(__GDKIOS_H_INSIDE__) && !defined(GTK_COMPILATION)
#error "Only <gdk/ios/gdkios.h> can be included directly."
#endif

#include <gdk/gdk.h>

G_BEGIN_DECLS

typedef struct _GdkIOSSurface GdkIOSSurface;
typedef struct _GdkIOSSurfaceClass GdkIOSSurfaceClass;

#define GDK_TYPE_IOS_SURFACE (gdk_ios_surface_get_type ())
#define GDK_IOS_SURFACE(object) (G_TYPE_CHECK_INSTANCE_CAST ((object), GDK_TYPE_IOS_SURFACE, GdkIOSSurface))
#define GDK_IS_IOS_SURFACE(object) (G_TYPE_CHECK_INSTANCE_TYPE ((object), GDK_TYPE_IOS_SURFACE))

GDK_AVAILABLE_IN_4_26
GType gdk_ios_surface_get_type (void);

typedef struct _GdkIOSToplevel GdkIOSToplevel;
typedef struct _GdkIOSToplevelClass GdkIOSToplevelClass;

#define GDK_TYPE_IOS_TOPLEVEL (gdk_ios_toplevel_get_type ())
#define GDK_IOS_TOPLEVEL(object) (G_TYPE_CHECK_INSTANCE_CAST ((object), GDK_TYPE_IOS_TOPLEVEL, GdkIOSToplevel))
#define GDK_IS_IOS_TOPLEVEL(object) (G_TYPE_CHECK_INSTANCE_TYPE ((object), GDK_TYPE_IOS_TOPLEVEL))

GDK_AVAILABLE_IN_4_26
GType gdk_ios_toplevel_get_type (void);

typedef struct _GdkIOSPopup GdkIOSPopup;
typedef struct _GdkIOSPopupClass GdkIOSPopupClass;

#define GDK_TYPE_IOS_POPUP (gdk_ios_popup_get_type ())
#define GDK_IOS_POPUP(object) (G_TYPE_CHECK_INSTANCE_CAST ((object), GDK_TYPE_IOS_POPUP, GdkIOSPopup))
#define GDK_IS_IOS_POPUP(object) (G_TYPE_CHECK_INSTANCE_TYPE ((object), GDK_TYPE_IOS_POPUP))

GDK_AVAILABLE_IN_4_26
GType gdk_ios_popup_get_type (void);

G_DEFINE_AUTOPTR_CLEANUP_FUNC (GdkIOSSurface, g_object_unref)

G_END_DECLS
