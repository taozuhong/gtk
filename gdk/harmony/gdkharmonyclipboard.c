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

#include "gdkclipboardprivate.h"
#include "gdkcontentformats.h"
#include "gdkcontentprovider.h"

#include "gdkharmonyclipboard-private.h"

G_DEFINE_TYPE (GdkHarmonyClipboard, gdk_harmony_clipboard, GDK_TYPE_CLIPBOARD)

typedef struct
{
  GTask *task;
  GMemoryOutputStream *stream;
} HarmonyClipboardRead;

static void
gdk_harmony_clipboard_write_done (GObject *source,
                                  GAsyncResult *result,
                                  gpointer user_data)
{
  HarmonyClipboardRead *read = user_data;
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
gdk_harmony_clipboard_read_async (GdkClipboard *clipboard,
                                  GdkContentFormats *formats,
                                  int io_priority,
                                  GCancellable *cancellable,
                                  GAsyncReadyCallback callback,
                                  gpointer user_data)
{
  GdkContentFormats *available = gdk_clipboard_get_formats (clipboard);
  GdkContentProvider *content = gdk_clipboard_get_content (clipboard);
  HarmonyClipboardRead *read;
  GTask *task;
  const char *mime_type;

  task = g_task_new (clipboard, cancellable, callback, user_data);
  g_task_set_source_tag (task, gdk_harmony_clipboard_read_async);
  g_task_set_priority (task, io_priority);

  mime_type = available != NULL ? gdk_content_formats_match_mime_type (available, formats) : NULL;
  if (mime_type == NULL || content == NULL)
    {
      g_task_return_new_error (task, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                               "No compatible transfer format found");
      return;
    }

  g_task_set_task_data (task, g_strdup (mime_type), g_free);
  read = g_new0 (HarmonyClipboardRead, 1);
  read->task = task;
  read->stream = G_MEMORY_OUTPUT_STREAM (g_memory_output_stream_new_resizable ());
  gdk_content_provider_write_mime_type_async (content, mime_type,
                                              G_OUTPUT_STREAM (read->stream),
                                              io_priority, cancellable,
                                              gdk_harmony_clipboard_write_done,
                                              read);
  g_object_unref (task);
}

static GInputStream *
gdk_harmony_clipboard_read_finish (GdkClipboard *clipboard,
                                   GAsyncResult *result,
                                   const char **out_mime_type,
                                   GError **error)
{
  GTask *task = G_TASK (result);
  GInputStream *stream;

  g_return_val_if_fail (g_task_is_valid (result, clipboard), NULL);

  stream = g_task_propagate_pointer (task, error);
  if (stream != NULL && out_mime_type != NULL)
    *out_mime_type = g_task_get_task_data (task);

  return stream;
}

static gboolean
gdk_harmony_clipboard_claim (GdkClipboard *clipboard,
                             GdkContentFormats *formats,
                             gboolean local,
                             GdkContentProvider *content)
{
  GdkHarmonyClipboard *self = GDK_HARMONY_CLIPBOARD (clipboard);
  GdkClipboardClass *parent_class = GDK_CLIPBOARD_CLASS (gdk_harmony_clipboard_parent_class);

  if (!parent_class->claim (clipboard, formats, local, content))
    return FALSE;

  g_clear_pointer (&self->text, g_free);
  if (content != NULL &&
      (gdk_content_formats_contain_mime_type (formats, "text/plain;charset=utf-8") ||
       gdk_content_formats_contain_mime_type (formats, "UTF8_STRING")))
    {
      GValue value = G_VALUE_INIT;
      GError *error = NULL;

      g_value_init (&value, G_TYPE_STRING);
      if (gdk_content_provider_get_value (content, &value, &error))
        {
          if (G_VALUE_HOLDS_STRING (&value))
            self->text = g_value_dup_string (&value);
          g_value_unset (&value);
        }
      else
        g_error_free (error);
    }

  return TRUE;
}

static void
gdk_harmony_clipboard_finalize (GObject *object)
{
  GdkHarmonyClipboard *self = GDK_HARMONY_CLIPBOARD (object);

  g_clear_pointer (&self->text, g_free);

  G_OBJECT_CLASS (gdk_harmony_clipboard_parent_class)->finalize (object);
}

static void
gdk_harmony_clipboard_class_init (GdkHarmonyClipboardClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GdkClipboardClass *clipboard_class = GDK_CLIPBOARD_CLASS (klass);

  object_class->finalize = gdk_harmony_clipboard_finalize;
  clipboard_class->claim = gdk_harmony_clipboard_claim;
  clipboard_class->read_async = gdk_harmony_clipboard_read_async;
  clipboard_class->read_finish = gdk_harmony_clipboard_read_finish;
}

static void
gdk_harmony_clipboard_init (GdkHarmonyClipboard *self)
{
}

GdkClipboard *
_gdk_harmony_clipboard_new (GdkDisplay *display)
{
  return g_object_new (GDK_TYPE_HARMONY_CLIPBOARD,
                       "display", display,
                       NULL);
}
