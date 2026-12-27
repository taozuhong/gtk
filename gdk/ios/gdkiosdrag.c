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

#import <UIKit/UIKit.h>

#include "gdkdisplayprivate.h"
#include "gdkdragprivate.h"
#include "gdkdragsurfaceprivate.h"
#include "gdksurfaceprivate.h"

#include "gdkiosdrag-private.h"
#include "gdkiossurface-private.h"

typedef struct _GdkIOSDragSurface GdkIOSDragSurface;
typedef struct _GdkIOSDragSurfaceClass GdkIOSDragSurfaceClass;
typedef struct _GdkIOSDrag GdkIOSDrag;
typedef struct _GdkIOSDragClass GdkIOSDragClass;

#define GDK_TYPE_IOS_DRAG_SURFACE (gdk_ios_drag_surface_get_type ())
#define GDK_IOS_DRAG_SURFACE(obj) \
  (G_TYPE_CHECK_INSTANCE_CAST ((obj), GDK_TYPE_IOS_DRAG_SURFACE, GdkIOSDragSurface))

#define GDK_TYPE_IOS_DRAG (gdk_ios_drag_get_type ())
#define GDK_IOS_DRAG(obj) \
  (G_TYPE_CHECK_INSTANCE_CAST ((obj), GDK_TYPE_IOS_DRAG, GdkIOSDrag))

GType gdk_ios_drag_surface_get_type (void);
GType gdk_ios_drag_get_type (void);

struct _GdkIOSDragSurface
{
  GdkIOSSurface parent_instance;
};

struct _GdkIOSDragSurfaceClass
{
  GdkIOSSurfaceClass parent_class;
};

static void gdk_ios_drag_surface_iface_init (GdkDragSurfaceInterface *iface);
G_DEFINE_TYPE_WITH_CODE (GdkIOSDragSurface, gdk_ios_drag_surface,
                         GDK_TYPE_IOS_SURFACE,
                         G_IMPLEMENT_INTERFACE (GDK_TYPE_DRAG_SURFACE,
                                                gdk_ios_drag_surface_iface_init))

static gboolean
gdk_ios_drag_surface_present (GdkDragSurface *drag_surface,
                              int             width,
                              int             height)
{
  GdkIOSSurface *self = GDK_IOS_SURFACE (drag_surface);
  GdkSurface *surface = GDK_SURFACE (drag_surface);

  _gdk_ios_surface_attach_layer (self);
  _gdk_ios_surface_apply_frame (self, 0, 0, width, height);
  if (self->layer != NULL)
    {
      CALayer *layer = (__bridge CALayer *) self->layer;
      layer.hidden = NO;
      layer.zPosition = 200;
    }
  gdk_surface_set_is_mapped (surface, TRUE);

  return TRUE;
}

static void
gdk_ios_drag_surface_iface_init (GdkDragSurfaceInterface *iface)
{
  iface->present = gdk_ios_drag_surface_present;
}

static void
gdk_ios_drag_surface_class_init (GdkIOSDragSurfaceClass *klass)
{
}

static void
gdk_ios_drag_surface_init (GdkIOSDragSurface *self)
{
}

struct _GdkIOSDrag
{
  GdkDrag parent_instance;

  GdkIOSDragSurface *drag_surface;
  int hot_x;
  int hot_y;
  gboolean cancelled;
};

struct _GdkIOSDragClass
{
  GdkDragClass parent_class;
};

static GdkIOSDrag *current_drag;

G_DEFINE_TYPE (GdkIOSDrag, gdk_ios_drag, GDK_TYPE_DRAG)

static GdkSurface *
gdk_ios_drag_get_drag_surface (GdkDrag *drag)
{
  GdkIOSDrag *self = GDK_IOS_DRAG (drag);

  return GDK_SURFACE (self->drag_surface);
}

static void
gdk_ios_drag_set_hotspot (GdkDrag *drag,
                          int      hot_x,
                          int      hot_y)
{
  GdkIOSDrag *self = GDK_IOS_DRAG (drag);

  self->hot_x = hot_x;
  self->hot_y = hot_y;
}

static void
gdk_ios_drag_cancel (GdkDrag             *drag,
                     GdkDragCancelReason  reason)
{
  GdkIOSDrag *self = GDK_IOS_DRAG (drag);

  if (self->cancelled)
    return;
  self->cancelled = TRUE;

  gdk_surface_hide (GDK_SURFACE (self->drag_surface));
  gdk_drag_drop_done (drag, FALSE);
}

static void
gdk_ios_drag_drop_done (GdkDrag  *drag,
                        gboolean  success)
{
  GdkIOSDrag *self = GDK_IOS_DRAG (drag);

  gdk_surface_hide (GDK_SURFACE (self->drag_surface));

  if (current_drag == self)
    current_drag = NULL;
}

static void
gdk_ios_drag_constructed (GObject *object)
{
  GdkIOSDrag *self = GDK_IOS_DRAG (object);

  G_OBJECT_CLASS (gdk_ios_drag_parent_class)->constructed (object);

  self->drag_surface = g_object_new (GDK_TYPE_IOS_DRAG_SURFACE,
                                     "display", gdk_drag_get_display (GDK_DRAG (self)),
                                     NULL);
}

static void
gdk_ios_drag_finalize (GObject *object)
{
  GdkIOSDrag *self = GDK_IOS_DRAG (object);
  GdkSurface *surface = GDK_SURFACE (self->drag_surface);

  if (surface != NULL &&
      !GDK_SURFACE_DESTROYED (surface))
    {
      gdk_surface_set_is_mapped (surface, FALSE);
      _gdk_surface_destroy (surface, TRUE);
    }
  g_clear_object (&self->drag_surface);

  if (current_drag == self)
    current_drag = NULL;

  G_OBJECT_CLASS (gdk_ios_drag_parent_class)->finalize (object);
}

static void
gdk_ios_drag_class_init (GdkIOSDragClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GdkDragClass *drag_class = GDK_DRAG_CLASS (klass);

  object_class->constructed = gdk_ios_drag_constructed;
  object_class->finalize = gdk_ios_drag_finalize;

  drag_class->get_drag_surface = gdk_ios_drag_get_drag_surface;
  drag_class->set_hotspot = gdk_ios_drag_set_hotspot;
  drag_class->cancel = gdk_ios_drag_cancel;
  drag_class->drop_done = gdk_ios_drag_drop_done;
}

static void
gdk_ios_drag_init (GdkIOSDrag *self)
{
}

GdkDrag *
_gdk_ios_surface_drag_begin (GdkSurface         *surface,
                             GdkDevice          *device,
                             GdkContentProvider *content,
                             GdkDragAction       actions,
                             double              dx,
                             double              dy)
{
  GdkIOSDrag *drag;
  GdkDragAction selected_action;

  if (actions & GDK_ACTION_MOVE)
    selected_action = GDK_ACTION_MOVE;
  else
    selected_action = GDK_ACTION_COPY;

  drag = g_object_new (GDK_TYPE_IOS_DRAG,
                       "device", device,
                       "content", content,
                       "selected-action", selected_action,
                       "actions", actions,
                       "surface", surface,
                       NULL);
  drag->hot_x = (int) dx;
  drag->hot_y = (int) dy;
  current_drag = drag;

  return GDK_DRAG (drag);
}

GdkDrag *
_gdk_ios_drag_get_current (void)
{
  return current_drag != NULL ? GDK_DRAG (current_drag) : NULL;
}
