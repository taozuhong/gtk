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

#include <gio/gio.h>

#include "gdkcontentformats.h"
#include "gdkcontentprovider.h"
#include "gdkdragprivate.h"
#include "gdkdragsurfaceprivate.h"
#include "gdkdropprivate.h"
#include "gdksurfaceprivate.h"

#include "gdkharmonydisplay-private.h"
#include "gdkharmonydnd-private.h"
#include "gdkharmonyevents-private.h"
#include "gdkharmonysurface-private.h"

#define GDK_TYPE_HARMONY_DRAG_SURFACE (gdk_harmony_drag_surface_get_type ())
#define GDK_HARMONY_DRAG_SURFACE(obj) \
  (G_TYPE_CHECK_INSTANCE_CAST ((obj), GDK_TYPE_HARMONY_DRAG_SURFACE, GdkHarmonyDragSurface))
#define GDK_TYPE_HARMONY_DRAG (gdk_harmony_drag_get_type ())
#define GDK_HARMONY_DRAG(obj) \
  (G_TYPE_CHECK_INSTANCE_CAST ((obj), GDK_TYPE_HARMONY_DRAG, GdkHarmonyDrag))
#define GDK_TYPE_HARMONY_DROP (gdk_harmony_drop_get_type ())
#define GDK_HARMONY_DROP(obj) \
  (G_TYPE_CHECK_INSTANCE_CAST ((obj), GDK_TYPE_HARMONY_DROP, GdkHarmonyDrop))

typedef struct _GdkHarmonyDragSurface GdkHarmonyDragSurface;
typedef struct _GdkHarmonyDragSurfaceClass GdkHarmonyDragSurfaceClass;
typedef struct _GdkHarmonyDrag GdkHarmonyDrag;
typedef struct _GdkHarmonyDragClass GdkHarmonyDragClass;
typedef struct _GdkHarmonyDrop GdkHarmonyDrop;
typedef struct _GdkHarmonyDropClass GdkHarmonyDropClass;

struct _GdkHarmonyDragSurface
{
  GdkHarmonySurface parent_instance;

  GdkHarmonyDrag *drag;
  int hot_x;
  int hot_y;
};

struct _GdkHarmonyDragSurfaceClass
{
  GdkHarmonySurfaceClass parent_class;
};

struct _GdkHarmonyDrag
{
  GdkDrag parent_instance;

  GdkHarmonyDisplay *display;
  GdkHarmonyDragSurface *drag_surface;
  GdkHarmonyDrop *drop;
  GdkSurface *target;
  int hot_x;
  int hot_y;
};

struct _GdkHarmonyDragClass
{
  GdkDragClass parent_class;
};

struct _GdkHarmonyDrop
{
  GdkDrop parent_instance;

  GdkContentProvider *content;
  GdkHarmonyDrag *drag;
  GdkDragAction actions;
  gboolean finished;
};

struct _GdkHarmonyDropClass
{
  GdkDropClass parent_class;
};

GType gdk_harmony_drag_surface_get_type (void);
GType gdk_harmony_drag_get_type (void);
GType gdk_harmony_drop_get_type (void);

static void gdk_harmony_drag_surface_iface_init (GdkDragSurfaceInterface *iface);

G_DEFINE_TYPE_WITH_CODE (GdkHarmonyDragSurface, gdk_harmony_drag_surface,
                         GDK_TYPE_HARMONY_SURFACE,
                         G_IMPLEMENT_INTERFACE (GDK_TYPE_DRAG_SURFACE,
                                                gdk_harmony_drag_surface_iface_init))

G_DEFINE_TYPE (GdkHarmonyDrag, gdk_harmony_drag, GDK_TYPE_DRAG)
G_DEFINE_TYPE (GdkHarmonyDrop, gdk_harmony_drop, GDK_TYPE_DROP)

static gboolean
gdk_harmony_drag_surface_present (GdkDragSurface *drag_surface,
                                  int width,
                                  int height)
{
  GdkHarmonyDragSurface *self = GDK_HARMONY_DRAG_SURFACE (drag_surface);
  GdkSurface *surface = GDK_SURFACE (self);

  if (surface->width != width || surface->height != height)
    _gdk_harmony_surface_apply_frame (GDK_HARMONY_SURFACE (self),
                                      surface->x, surface->y, width, height);

  return TRUE;
}

static void
gdk_harmony_drag_surface_iface_init (GdkDragSurfaceInterface *iface)
{
  iface->present = gdk_harmony_drag_surface_present;
}

static void
gdk_harmony_drag_surface_class_init (GdkHarmonyDragSurfaceClass *klass)
{
}

static void
gdk_harmony_drag_surface_init (GdkHarmonyDragSurface *self)
{
}

typedef struct
{
  GTask *task;
  GMemoryOutputStream *stream;
} HarmonyDropRead;

static void
gdk_harmony_drop_write_done (GObject *source,
                             GAsyncResult *result,
                             gpointer user_data)
{
  HarmonyDropRead *read = user_data;
  GError *error = NULL;
  GInputStream *input;
  gsize size;

  if (!gdk_content_provider_write_mime_type_finish (GDK_CONTENT_PROVIDER (source),
                                                    result, &error))
    {
      g_task_return_error (read->task, error);
      g_object_unref (read->stream);
      g_free (read);
      return;
    }

  size = g_memory_output_stream_get_data_size (read->stream);
  input = g_memory_input_stream_new_from_data (g_memory_output_stream_steal_data (read->stream),
                                               (gssize) size, g_free);
  g_task_return_pointer (read->task, input, g_object_unref);
  g_object_unref (read->stream);
  g_free (read);
}

static void
gdk_harmony_drop_read_async (GdkDrop *drop,
                             GdkContentFormats *formats,
                             int io_priority,
                             GCancellable *cancellable,
                             GAsyncReadyCallback callback,
                             gpointer user_data)
{
  GdkHarmonyDrop *self = GDK_HARMONY_DROP (drop);
  GdkContentFormats *content_formats;
  HarmonyDropRead *read;
  GTask *task;
  const char *mime_type;

  task = g_task_new (drop, cancellable, callback, user_data);
  g_task_set_source_tag (task, gdk_harmony_drop_read_async);
  g_task_set_priority (task, io_priority);

  content_formats = gdk_content_provider_ref_formats (self->content);
  content_formats = gdk_content_formats_union_serialize_mime_types (content_formats);
  mime_type = gdk_content_formats_match_mime_type (content_formats, formats);
  gdk_content_formats_unref (content_formats);

  if (mime_type == NULL)
    {
      g_task_return_new_error (task, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                               "No compatible transfer format found");
      return;
    }

  g_task_set_task_data (task, g_strdup (mime_type), g_free);
  read = g_new0 (HarmonyDropRead, 1);
  read->task = task;
  read->stream = G_MEMORY_OUTPUT_STREAM (g_memory_output_stream_new_resizable ());
  gdk_content_provider_write_mime_type_async (self->content, mime_type,
                                              G_OUTPUT_STREAM (read->stream),
                                              io_priority, cancellable,
                                              gdk_harmony_drop_write_done, read);
  g_object_unref (task);
}

static GInputStream *
gdk_harmony_drop_read_finish (GdkDrop *drop,
                              GAsyncResult *result,
                              const char **out_mime_type,
                              GError **error)
{
  GTask *task = G_TASK (result);
  GInputStream *stream;

  g_return_val_if_fail (g_task_is_valid (result, drop), NULL);

  stream = g_task_propagate_pointer (task, error);
  if (stream != NULL && out_mime_type != NULL)
    *out_mime_type = g_task_get_task_data (task);

  return stream;
}

static void
gdk_harmony_drop_status (GdkDrop *drop,
                         GdkDragAction actions,
                         GdkDragAction preferred)
{
  GdkHarmonyDrop *self = GDK_HARMONY_DROP (drop);

  if (self->finished)
    return;

  self->actions = actions;
  if (preferred != 0)
    gdk_drag_set_selected_action (GDK_DRAG (self->drag), preferred);
}

static void
gdk_harmony_drop_finish (GdkDrop *drop,
                         GdkDragAction action)
{
  GdkHarmonyDrop *self = GDK_HARMONY_DROP (drop);

  self->finished = TRUE;
  if (action != 0)
    gdk_drag_set_selected_action (GDK_DRAG (self->drag), action);
  gdk_drag_drop_done (GDK_DRAG (self->drag), action != 0);
}

static void
gdk_harmony_drop_finalize (GObject *object)
{
  GdkHarmonyDrop *self = GDK_HARMONY_DROP (object);

  g_clear_object (&self->content);

  G_OBJECT_CLASS (gdk_harmony_drop_parent_class)->finalize (object);
}

static void
gdk_harmony_drop_class_init (GdkHarmonyDropClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GdkDropClass *drop_class = GDK_DROP_CLASS (klass);

  object_class->finalize = gdk_harmony_drop_finalize;
  drop_class->read_async = gdk_harmony_drop_read_async;
  drop_class->read_finish = gdk_harmony_drop_read_finish;
  drop_class->status = gdk_harmony_drop_status;
  drop_class->finish = gdk_harmony_drop_finish;
}

static void
gdk_harmony_drop_init (GdkHarmonyDrop *self)
{
}

static GdkSurface *
gdk_harmony_drag_get_drag_surface (GdkDrag *drag)
{
  GdkHarmonyDrag *self = GDK_HARMONY_DRAG (drag);

  return GDK_SURFACE (self->drag_surface);
}

static void
gdk_harmony_drag_set_hotspot (GdkDrag *drag,
                              int hot_x,
                              int hot_y)
{
  GdkHarmonyDrag *self = GDK_HARMONY_DRAG (drag);

  self->hot_x = hot_x;
  self->hot_y = hot_y;
  self->drag_surface->hot_x = hot_x;
  self->drag_surface->hot_y = hot_y;
}

static void
gdk_harmony_drag_cancel (GdkDrag *drag,
                         GdkDragCancelReason reason)
{
  GdkHarmonyDrag *self = GDK_HARMONY_DRAG (drag);
  GdkHarmonyDisplay *display = self->display;

  if (display != NULL && display->drag == self)
    display->drag = NULL;

  gdk_drag_drop_done (drag, FALSE);
}

static void
gdk_harmony_drag_finalize (GObject *object)
{
  GdkHarmonyDrag *self = GDK_HARMONY_DRAG (object);
  GdkHarmonyDisplay *display = self->display;

  if (display != NULL && display->drag == self)
    display->drag = NULL;

  if (self->drag_surface != NULL)
    {
      GdkSurface *surface = GDK_SURFACE (self->drag_surface);

      if (display != NULL)
        display->popups = g_list_remove (display->popups, self->drag_surface);
      gdk_surface_destroy (surface);
    }
  g_clear_object (&self->drag_surface);
  g_clear_object (&self->drop);

  G_OBJECT_CLASS (gdk_harmony_drag_parent_class)->finalize (object);
}

static void
gdk_harmony_drag_class_init (GdkHarmonyDragClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GdkDragClass *drag_class = GDK_DRAG_CLASS (klass);

  object_class->finalize = gdk_harmony_drag_finalize;
  drag_class->get_drag_surface = gdk_harmony_drag_get_drag_surface;
  drag_class->set_hotspot = gdk_harmony_drag_set_hotspot;
  drag_class->cancel = gdk_harmony_drag_cancel;
}

static void
gdk_harmony_drag_init (GdkHarmonyDrag *self)
{
}

GdkDrag *
_gdk_harmony_surface_drag_begin (GdkSurface *surface,
                                 GdkDevice *device,
                                 GdkContentProvider *content,
                                 GdkDragAction actions,
                                 double dx,
                                 double dy)
{
  GdkHarmonyDisplay *display = GDK_HARMONY_DISPLAY (gdk_surface_get_display (surface));
  GdkHarmonyDrag *drag;
  GdkHarmonyDrop *drop;
  double root_x = 0;
  double root_y = 0;

  if (display->drag != NULL)
    return NULL;

  _gdk_harmony_events_get_pointer_state (&root_x, &root_y, NULL);

  drag = g_object_new (GDK_TYPE_HARMONY_DRAG,
                       "content", content,
                       "device", device,
                       "actions", actions,
                       "surface", surface,
                       NULL);
  drag->display = display;
  drag->hot_x = (int) dx;
  drag->hot_y = (int) dy;

  drag->drag_surface = g_object_new (GDK_TYPE_HARMONY_DRAG_SURFACE,
                                     "display", GDK_DISPLAY (display),
                                     NULL);
  drag->drag_surface->drag = drag;
  drag->drag_surface->hot_x = (int) dx;
  drag->drag_surface->hot_y = (int) dy;
  gdk_surface_set_is_mapped (GDK_SURFACE (drag->drag_surface), TRUE);
  display->popups = g_list_prepend (display->popups, drag->drag_surface);

  drop = g_object_new (GDK_TYPE_HARMONY_DROP,
                       "device", device,
                       "display", GDK_DISPLAY (display),
                       NULL);
  drop->content = g_object_ref (content);
  drop->drag = drag;
  drag->drop = drop;
  gdk_drop_set_actions (GDK_DROP (drop), actions);

  display->drag = drag;
  gdk_drag_set_selected_action (GDK_DRAG (drag), actions);

  _gdk_harmony_dnd_handle_motion (display, root_x, root_y,
                                  (guint32) (g_get_monotonic_time () / 1000));

  return GDK_DRAG (drag);
}

gboolean
_gdk_harmony_dnd_handle_motion (GdkHarmonyDisplay *display,
                                double x,
                                double y,
                                guint32 time)
{
  GdkHarmonyDrag *drag = display->drag;
  GdkHarmonySurface *target;
  double local_x = 0;
  double local_y = 0;

  if (drag == NULL)
    return FALSE;

  _gdk_harmony_surface_apply_frame (GDK_HARMONY_SURFACE (drag->drag_surface),
                                    (int) (x - drag->hot_x),
                                    (int) (y - drag->hot_y),
                                    GDK_SURFACE (drag->drag_surface)->width,
                                    GDK_SURFACE (drag->drag_surface)->height);

  target = _gdk_harmony_display_surface_at (display, x, y, &local_x, &local_y);
  if (target == GDK_HARMONY_SURFACE (drag->drag_surface))
    target = NULL;

  if (target != NULL && GDK_SURFACE (target) == drag->target)
    {
      gdk_drop_emit_motion_event (GDK_DROP (drag->drop), FALSE,
                                  local_x, local_y, time);
    }
  else
    {
      if (drag->target != NULL)
        gdk_drop_emit_leave_event (GDK_DROP (drag->drop), FALSE, time);

      drag->target = target != NULL ? GDK_SURFACE (target) : NULL;

      if (drag->target != NULL)
        gdk_drop_emit_enter_event (GDK_DROP (drag->drop), FALSE,
                                   local_x, local_y, time);
    }

  _gdk_harmony_display_schedule_present (display);

  return TRUE;
}

gboolean
_gdk_harmony_dnd_handle_drop (GdkHarmonyDisplay *display,
                              double x,
                              double y,
                              guint32 time)
{
  GdkHarmonyDrag *drag = display->drag;
  double local_x = 0;
  double local_y = 0;
  GdkHarmonySurface *target;

  if (drag == NULL)
    return FALSE;

  target = _gdk_harmony_display_surface_at (display, x, y, &local_x, &local_y);
  if (drag->target != NULL && target != NULL &&
      GDK_SURFACE (target) == drag->target)
    gdk_drop_emit_drop_event (GDK_DROP (drag->drop), FALSE,
                              local_x, local_y, time);
  else
    gdk_drag_drop_done (GDK_DRAG (drag), FALSE);

  return TRUE;
}

void
_gdk_harmony_dnd_cancel (GdkHarmonyDisplay *display)
{
  GdkHarmonyDrag *drag = display->drag;

  if (drag == NULL)
    return;

  gdk_drag_cancel (GDK_DRAG (drag), GDK_DRAG_CANCEL_USER_CANCELLED);
}
