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

#include <glib/gi18n.h>

#include "gdkcontentformats.h"
#include "gdkdropprivate.h"

#include "gdkiosdnd-private.h"
#include "gdkiosdrop-private.h"

typedef struct _GdkIOSDrop GdkIOSDrop;
typedef struct _GdkIOSDropClass GdkIOSDropClass;

#define GDK_IOS_DROP(obj) \
  (G_TYPE_CHECK_INSTANCE_CAST ((obj), GDK_TYPE_IOS_DROP, GdkIOSDrop))
#define GDK_IS_IOS_DROP(obj) \
  (G_TYPE_CHECK_INSTANCE_TYPE ((obj), GDK_TYPE_IOS_DROP))

GType gdk_ios_drop_get_type (void);

struct _GdkIOSDrop
{
  GdkDrop parent_instance;

  gpointer item_provider; /* NSItemProvider*, owned (__bridge_retained) */
  GdkDragAction possible_actions;
  GdkDragAction preferred_action;
  GdkDragAction committed_action;
};

struct _GdkIOSDropClass
{
  GdkDropClass parent_class;
};

G_DEFINE_TYPE (GdkIOSDrop, gdk_ios_drop, GDK_TYPE_DROP)

static void
gdk_ios_drop_status (GdkDrop       *drop,
                     GdkDragAction  actions,
                     GdkDragAction  preferred)
{
  GdkIOSDrop *self = GDK_IOS_DROP (drop);

  self->possible_actions = actions;
  self->preferred_action = preferred;
}

static void
gdk_ios_drop_finish (GdkDrop       *drop,
                     GdkDragAction  action)
{
  GdkIOSDrop *self = GDK_IOS_DROP (drop);
  GdkDrag *drag;

  self->committed_action = action;

  drag = gdk_drop_get_drag (drop);
  if (action == 0 || drag == NULL)
    return;

  g_object_ref (drag);
  g_signal_emit_by_name (drag, "drop-performed");
  gdk_drag_drop_done (drag, TRUE);
  g_signal_emit_by_name (drag, "dnd-finished");
  g_object_unref (drag);
}

typedef struct
{
  GTask *task;
} GdkIOSDropRead;

static void
gdk_ios_drop_read_done (NSData  *data,
                        NSError *error,
                        gpointer user_data)
{
  GdkIOSDropRead *read = user_data;

  if (data != nil && error == nil)
    {
      gsize length = data.length;
      gchar *copy = g_memdup2 (data.bytes, length);
      GInputStream *stream = g_memory_input_stream_new_from_data (copy, length, g_free);

      g_task_return_pointer (read->task, stream, g_object_unref);
    }
  else
    {
      g_task_return_new_error (read->task, G_IO_ERROR, G_IO_ERROR_FAILED,
                               "Failed to load dropped content: %s",
                               error != nil
                                   ? error.localizedDescription.UTF8String
                                   : "unknown error");
    }

  g_object_unref (read->task);
  g_free (read);
}

static void
gdk_ios_drop_read_async (GdkDrop            *drop,
                         GdkContentFormats  *formats,
                         int                 io_priority,
                         GCancellable       *cancellable,
                         GAsyncReadyCallback callback,
                         gpointer            user_data)
{
  GdkIOSDrop *self = GDK_IOS_DROP (drop);
  GdkContentFormats *available;
  const char *mime_type;
  NSItemProvider *provider;
  NSString *uti;
  GTask *task;
  GdkIOSDropRead *read;

  task = g_task_new (drop, cancellable, callback, user_data);
  g_task_set_source_tag (task, gdk_ios_drop_read_async);
  g_task_set_priority (task, io_priority);

  if (g_task_return_error_if_cancelled (task))
    {
      g_object_unref (task);
      return;
    }

  available = gdk_drop_get_formats (drop);
  mime_type = gdk_content_formats_match_mime_type (formats, available);
  if (mime_type == NULL)
    {
      g_task_return_new_error (task, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                               _("No compatible formats to transfer contents."));
      g_object_unref (task);
      return;
    }

  g_task_set_task_data (task, (gpointer) g_intern_string (mime_type), NULL);

  provider = self->item_provider != NULL
      ? (__bridge NSItemProvider *) self->item_provider
      : nil;
  uti = (__bridge NSString *) gdk_ios_dnd_uti_for_mime (mime_type);

  if (provider == nil || uti == nil ||
      ![provider hasItemConformingToTypeIdentifier:uti])
    {
      g_task_return_new_error (task, G_IO_ERROR, G_IO_ERROR_NOT_FOUND,
                               _("Dropped item does not provide the requested format."));
      g_object_unref (task);
      return;
    }

  read = g_new0 (GdkIOSDropRead, 1);
  read->task = task;

  [provider loadDataRepresentationForTypeIdentifier:uti
                                 completionHandler:^(NSData *data, NSError *error) {
    dispatch_async (dispatch_get_main_queue (), ^{
      gdk_ios_drop_read_done (data, error, read);
    });
  }];
}

static GInputStream *
gdk_ios_drop_read_finish (GdkDrop      *drop,
                          GAsyncResult *result,
                          const char  **out_mime_type,
                          GError      **error)
{
  GTask *task;

  g_return_val_if_fail (g_task_is_valid (result, drop), NULL);
  g_return_val_if_fail (g_task_get_source_tag (G_TASK (result)) ==
                        gdk_ios_drop_read_async, NULL);

  task = G_TASK (result);
  if (g_task_had_error (task))
    {
      if (out_mime_type)
        *out_mime_type = NULL;
      return g_task_propagate_pointer (task, error);
    }

  if (out_mime_type)
    *out_mime_type = g_task_get_task_data (task);

  return g_task_propagate_pointer (task, error);
}

static void
gdk_ios_drop_finalize (GObject *object)
{
  GdkIOSDrop *self = GDK_IOS_DROP (object);

  if (self->item_provider != NULL)
    {
      NSItemProvider *provider = (__bridge_transfer NSItemProvider *) self->item_provider;
      (void) provider;
    }
  self->item_provider = NULL;

  G_OBJECT_CLASS (gdk_ios_drop_parent_class)->finalize (object);
}

static void
gdk_ios_drop_class_init (GdkIOSDropClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GdkDropClass *drop_class = GDK_DROP_CLASS (klass);

  object_class->finalize = gdk_ios_drop_finalize;

  drop_class->status = gdk_ios_drop_status;
  drop_class->finish = gdk_ios_drop_finish;
  drop_class->read_async = gdk_ios_drop_read_async;
  drop_class->read_finish = gdk_ios_drop_read_finish;
}

static void
gdk_ios_drop_init (GdkIOSDrop *self)
{
}

void
gdk_ios_drop_set_item_provider (GdkDrop *drop,
                                gpointer item_provider)
{
  GdkIOSDrop *self = GDK_IOS_DROP (drop);

  g_return_if_fail (GDK_IS_IOS_DROP (drop));

  if (self->item_provider == item_provider)
    return;

  if (self->item_provider != NULL)
    {
      NSItemProvider *old = (__bridge_transfer NSItemProvider *) self->item_provider;
      (void) old;
    }

  if (item_provider != NULL)
    {
      NSItemProvider *provider = (__bridge NSItemProvider *) item_provider;
      self->item_provider = (__bridge_retained gpointer) provider;
    }
  else
    {
      self->item_provider = NULL;
    }
}

GdkDragAction
gdk_ios_drop_get_possible_actions (GdkDrop *drop)
{
  GdkIOSDrop *self = GDK_IOS_DROP (drop);

  g_return_val_if_fail (GDK_IS_IOS_DROP (drop), 0);

  return self->possible_actions;
}
