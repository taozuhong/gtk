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

#include <gdk/gdk.h>

#include "gdkclipboardprivate.h"
#include "gdkcontentformats.h"
#include "gdkcontentserializer.h"

#include "gdkiosclipboard-private.h"

typedef struct _GdkIOSClipboard GdkIOSClipboard;
typedef struct _GdkIOSClipboardClass GdkIOSClipboardClass;

#define GDK_TYPE_IOS_CLIPBOARD (gdk_ios_clipboard_get_type ())
#define GDK_IOS_CLIPBOARD(obj) \
  (G_TYPE_CHECK_INSTANCE_CAST ((obj), GDK_TYPE_IOS_CLIPBOARD, GdkIOSClipboard))
#define GDK_IS_IOS_CLIPBOARD(obj) \
  (G_TYPE_CHECK_INSTANCE_TYPE ((obj), GDK_TYPE_IOS_CLIPBOARD))

GType gdk_ios_clipboard_get_type (void);

struct _GdkIOSClipboard
{
  GdkClipboard parent_instance;

  gpointer pasteboard; /* UIPasteboard*, owned (__bridge_retained) */
  NSInteger last_change_count;
  guint poll_source;
};

struct _GdkIOSClipboardClass
{
  GdkClipboardClass parent_class;
};

G_DEFINE_TYPE (GdkIOSClipboard, gdk_ios_clipboard, GDK_TYPE_CLIPBOARD)

static UIPasteboard *
gdk_ios_clipboard_get_pasteboard (GdkIOSClipboard *self)
{
  return (__bridge UIPasteboard *) self->pasteboard;
}

static GdkContentFormats *
gdk_ios_clipboard_load_formats (GdkIOSClipboard *self)
{
  UIPasteboard *pasteboard = gdk_ios_clipboard_get_pasteboard (self);
  GPtrArray *mimes = g_ptr_array_new ();
  GdkContentFormats *formats;

  if ([pasteboard hasStrings])
    {
      g_ptr_array_add (mimes, (gpointer) "text/plain;charset=utf-8");
      g_ptr_array_add (mimes, (gpointer) "text/plain");
    }
  if ([pasteboard containsPasteboardTypes:@[@"public.html"]])
    g_ptr_array_add (mimes, (gpointer) "text/html");
  if ([pasteboard hasURLs])
    g_ptr_array_add (mimes, (gpointer) "text/uri-list");
  if ([pasteboard hasImages])
    {
      g_ptr_array_add (mimes, (gpointer) "image/png");
      g_ptr_array_add (mimes, (gpointer) "image/jpeg");
    }

  formats = gdk_content_formats_new ((const char **) mimes->pdata,
                                     mimes->len);
  g_ptr_array_free (mimes, TRUE);

  return formats;
}

static void
gdk_ios_clipboard_load_contents (GdkIOSClipboard *self)
{
  UIPasteboard *pasteboard = gdk_ios_clipboard_get_pasteboard (self);
  GdkContentFormats *formats;

  formats = gdk_ios_clipboard_load_formats (self);
  gdk_clipboard_claim_remote (GDK_CLIPBOARD (self), formats);
  gdk_content_formats_unref (formats);
  self->last_change_count = pasteboard.changeCount;
}

static gboolean
gdk_ios_clipboard_poll_cb (gpointer data)
{
  GdkIOSClipboard *self = data;
  UIPasteboard *pasteboard = gdk_ios_clipboard_get_pasteboard (self);

  if (pasteboard.changeCount != self->last_change_count)
    gdk_ios_clipboard_load_contents (self);

  return G_SOURCE_CONTINUE;
}

static NSData *
gdk_ios_clipboard_html_data (GdkIOSClipboard *self)
{
  UIPasteboard *pasteboard = gdk_ios_clipboard_get_pasteboard (self);
  id value;

  if (![pasteboard containsPasteboardTypes:@[@"public.html"]])
    return nil;

  value = [pasteboard valueForPasteboardType:@"public.html"];
  if ([value isKindOfClass:[NSString class]])
    return [(NSString *) value dataUsingEncoding:NSUTF8StringEncoding];
  if ([value isKindOfClass:[NSData class]])
    return value;

  return nil;
}

static NSData *
gdk_ios_clipboard_uri_list_data (GdkIOSClipboard *self)
{
  UIPasteboard *pasteboard = gdk_ios_clipboard_get_pasteboard (self);
  NSMutableArray<NSString *> *lines = [NSMutableArray array];

  for (NSURL *url in pasteboard.URLs)
    [lines addObject:url.absoluteString];

  if (lines.count == 0)
    return nil;

  return [[lines componentsJoinedByString:@"\r\n"]
      dataUsingEncoding:NSUTF8StringEncoding];
}

static NSData *
gdk_ios_clipboard_image_data (GdkIOSClipboard *self,
                              const char      *mime_type)
{
  UIPasteboard *pasteboard = gdk_ios_clipboard_get_pasteboard (self);
  UIImage *image = pasteboard.image;

  if (image == nil)
    return nil;

  if (g_str_equal (mime_type, "image/jpeg"))
    return UIImageJPEGRepresentation (image, 0.9);

  return UIImagePNGRepresentation (image);
}

/* Turns up to four concurrent provider writes into a single pasteboard
 * item, mirroring UIPasteboard's multi-representation items model. */
typedef struct
{
  GdkIOSClipboard *self;
  GMemoryOutputStream *text;
  GMemoryOutputStream *html;
  GMemoryOutputStream *uris;
  GMemoryOutputStream *png;
  guint pending;
} GdkIOSClipboardWrite;

static void
gdk_ios_clipboard_write_free (GdkIOSClipboardWrite *write)
{
  g_clear_object (&write->text);
  g_clear_object (&write->html);
  g_clear_object (&write->uris);
  g_clear_object (&write->png);
  g_clear_object (&write->self);
  g_free (write);
}

static void
gdk_ios_clipboard_apply_pasteboard (GdkIOSClipboardWrite *write)
{
  UIPasteboard *pasteboard = gdk_ios_clipboard_get_pasteboard (write->self);
  NSMutableDictionary *item = [NSMutableDictionary dictionary];

  if (write->text != NULL &&
      g_memory_output_stream_get_data_size (write->text) > 0)
    {
      NSData *data = [NSData dataWithBytes:g_memory_output_stream_get_data (write->text)
                                    length:g_memory_output_stream_get_data_size (write->text)];
      NSString *string = [[NSString alloc] initWithData:data
                                               encoding:NSUTF8StringEncoding];

      if (string != nil)
        item[@"public.utf8-plain-text"] = string;
    }

  if (write->html != NULL &&
      g_memory_output_stream_get_data_size (write->html) > 0)
    {
      NSData *data = [NSData dataWithBytes:g_memory_output_stream_get_data (write->html)
                                    length:g_memory_output_stream_get_data_size (write->html)];
      NSString *string = [[NSString alloc] initWithData:data
                                               encoding:NSUTF8StringEncoding];

      if (string != nil)
        item[@"public.html"] = string;
    }

  if (write->uris != NULL &&
      g_memory_output_stream_get_data_size (write->uris) > 0)
    {
      const char *uris = g_memory_output_stream_get_data (write->uris);
      gsize length = g_memory_output_stream_get_data_size (write->uris);
      gsize line_end = length;
      char *first;
      NSURL *url;

      for (gsize i = 0; i < length; i++)
        {
          if (uris[i] == '\r' || uris[i] == '\n')
            {
              line_end = i;
              break;
            }
        }

      first = g_strndup (uris, line_end);
      if (first[0] != '\0')
        {
          NSString *string = [NSString stringWithUTF8String:first];

          url = string != nil ? [NSURL URLWithString:string] : nil;
          if (url != nil)
            item[@"public.url"] = url;
        }

      g_free (first);
    }

  if (write->png != NULL &&
      g_memory_output_stream_get_data_size (write->png) > 0)
    {
      item[@"public.png"] = [NSData dataWithBytes:g_memory_output_stream_get_data (write->png)
                                           length:g_memory_output_stream_get_data_size (write->png)];
    }

  if (item.count == 0)
    {
      g_warning ("No compatible format to put on the iOS pasteboard");
      return;
    }

  [pasteboard setItems:@[item]];
  write->self->last_change_count = pasteboard.changeCount;
}

static void
gdk_ios_clipboard_write_cb (GObject      *provider,
                            GAsyncResult *result,
                            gpointer      data)
{
  GdkIOSClipboardWrite *write = data;
  GError *error = NULL;

  if (!gdk_content_provider_write_mime_type_finish (GDK_CONTENT_PROVIDER (provider),
                                                    result,
                                                    &error))
    {
      g_debug ("Failed to write clipboard content: %s", error->message);
      g_clear_error (&error);
    }

  if (--write->pending == 0)
    {
      gdk_ios_clipboard_apply_pasteboard (write);
      gdk_ios_clipboard_write_free (write);
    }
}

static void
gdk_ios_clipboard_send_to_pasteboard (GdkIOSClipboard    *self,
                                      GdkContentProvider *provider)
{
  GdkIOSClipboardWrite *write;
  GdkContentFormats *formats;
  const char *text_mime = NULL;
  struct {
    const char *mime;
    GMemoryOutputStream **stream;
  } targets[4];
  guint n_targets = 0;
  guint i;

  if (provider == NULL)
    return;

  formats = gdk_content_formats_union_serialize_mime_types (
      gdk_content_provider_ref_formats (provider));
  write = g_new0 (GdkIOSClipboardWrite, 1);
  write->self = g_object_ref (self);

  if (gdk_content_formats_contain_mime_type (formats, "text/plain;charset=utf-8"))
    text_mime = "text/plain;charset=utf-8";
  else if (gdk_content_formats_contain_mime_type (formats, "text/plain"))
    text_mime = "text/plain";

  if (text_mime != NULL)
    {
      targets[n_targets].mime = text_mime;
      targets[n_targets].stream = &write->text;
      n_targets++;
    }
  if (gdk_content_formats_contain_mime_type (formats, "text/html"))
    {
      targets[n_targets].mime = "text/html";
      targets[n_targets].stream = &write->html;
      n_targets++;
    }
  if (gdk_content_formats_contain_mime_type (formats, "text/uri-list"))
    {
      targets[n_targets].mime = "text/uri-list";
      targets[n_targets].stream = &write->uris;
      n_targets++;
    }
  if (gdk_content_formats_contain_mime_type (formats, "image/png"))
    {
      targets[n_targets].mime = "image/png";
      targets[n_targets].stream = &write->png;
      n_targets++;
    }

  if (n_targets == 0)
    {
      gdk_content_formats_unref (formats);
      gdk_ios_clipboard_write_free (write);
      return;
    }

  write->pending = n_targets;
  for (i = 0; i < n_targets; i++)
    *targets[i].stream = (GMemoryOutputStream *) g_memory_output_stream_new_resizable ();

  for (i = 0; i < n_targets; i++)
    gdk_content_provider_write_mime_type_async (provider,
                                                targets[i].mime,
                                                G_OUTPUT_STREAM (*targets[i].stream),
                                                G_PRIORITY_DEFAULT,
                                                NULL,
                                                gdk_ios_clipboard_write_cb,
                                                write);

  gdk_content_formats_unref (formats);
}

static void
gdk_ios_clipboard_read_async (GdkClipboard        *clipboard,
                              GdkContentFormats   *formats,
                              int                  io_priority,
                              GCancellable        *cancellable,
                              GAsyncReadyCallback  callback,
                              gpointer             user_data)
{
  GdkIOSClipboard *self = (GdkIOSClipboard *) clipboard;
  GdkContentFormats *available;
  const char *mime_type;
  const char *selected = NULL;
  GTask *task;

  task = g_task_new (clipboard, cancellable, callback, user_data);
  g_task_set_source_tag (task, gdk_ios_clipboard_read_async);
  g_task_set_priority (task, io_priority);

  if (g_task_return_error_if_cancelled (task))
    {
      g_object_unref (task);
      return;
    }

  available = gdk_ios_clipboard_load_formats (self);
  mime_type = gdk_content_formats_match_mime_type (formats, available);
  gdk_content_formats_unref (available);

  if (mime_type == NULL)
    {
      g_task_return_new_error (task, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                               _("No compatible formats to transfer clipboard contents."));
      g_object_unref (task);
      return;
    }

  selected = g_intern_string (mime_type);
  g_task_set_task_data (task, (gpointer) selected, NULL);

  if (g_str_equal (mime_type, "text/plain;charset=utf-8") ||
      g_str_equal (mime_type, "text/plain"))
    {
      UIPasteboard *pasteboard = gdk_ios_clipboard_get_pasteboard (self);
      GInputStream *stream = NULL;

      if (pasteboard.string != nil)
        {
          NSData *data = [pasteboard.string dataUsingEncoding:NSUTF8StringEncoding];

          if (data != nil)
            {
              gchar *copy = g_memdup2 (data.bytes, data.length);
              stream = g_memory_input_stream_new_from_data (copy, data.length, g_free);
            }
        }
      if (stream != NULL)
        g_task_return_pointer (task, stream, g_object_unref);
      else
        g_task_return_new_error (task, G_IO_ERROR, G_IO_ERROR_NOT_FOUND,
                                 _("Clipboard does not contain text."));
    }
  else if (g_str_equal (mime_type, "text/html"))
    {
      NSData *data = gdk_ios_clipboard_html_data (self);
      GInputStream *stream = NULL;

      if (data != nil)
        {
          gchar *copy = g_memdup2 (data.bytes, data.length);
          stream = g_memory_input_stream_new_from_data (copy, data.length, g_free);
        }
      if (stream != NULL)
        g_task_return_pointer (task, stream, g_object_unref);
      else
        g_task_return_new_error (task, G_IO_ERROR, G_IO_ERROR_NOT_FOUND,
                                 _("Clipboard does not contain HTML."));
    }
  else if (g_str_equal (mime_type, "text/uri-list"))
    {
      NSData *data = gdk_ios_clipboard_uri_list_data (self);
      GInputStream *stream = NULL;

      if (data != nil)
        {
          gchar *copy = g_memdup2 (data.bytes, data.length);
          stream = g_memory_input_stream_new_from_data (copy, data.length, g_free);
        }
      if (stream != NULL)
        g_task_return_pointer (task, stream, g_object_unref);
      else
        g_task_return_new_error (task, G_IO_ERROR, G_IO_ERROR_NOT_FOUND,
                                 _("Clipboard does not contain URIs."));
    }
  else
    {
      NSData *data = gdk_ios_clipboard_image_data (self, mime_type);
      GInputStream *stream = NULL;

      if (data != nil)
        {
          gchar *copy = g_memdup2 (data.bytes, data.length);
          stream = g_memory_input_stream_new_from_data (copy, data.length, g_free);
        }
      if (stream != NULL)
        g_task_return_pointer (task, stream, g_object_unref);
      else
        g_task_return_new_error (task, G_IO_ERROR, G_IO_ERROR_NOT_FOUND,
                                 _("Clipboard does not contain an image."));
    }

  g_object_unref (task);
}

static GInputStream *
gdk_ios_clipboard_read_finish (GdkClipboard  *clipboard,
                               GAsyncResult  *result,
                               const char   **out_mime_type,
                               GError       **error)
{
  GTask *task;

  g_return_val_if_fail (g_task_is_valid (result, clipboard), NULL);
  g_return_val_if_fail (g_task_get_source_tag (G_TASK (result)) ==
                        gdk_ios_clipboard_read_async, NULL);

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

static gboolean
gdk_ios_clipboard_claim (GdkClipboard       *clipboard,
                         GdkContentFormats  *formats,
                         gboolean            local,
                         GdkContentProvider *provider)
{
  GdkIOSClipboard *self = (GdkIOSClipboard *) clipboard;
  gboolean result;

  result = GDK_CLIPBOARD_CLASS (gdk_ios_clipboard_parent_class)->claim (clipboard,
                                                                        formats,
                                                                        local,
                                                                        provider);

  if (local && provider != NULL)
    gdk_ios_clipboard_send_to_pasteboard (self, provider);

  return result;
}

static void
gdk_ios_clipboard_constructed (GObject *object)
{
  GdkIOSClipboard *self = (GdkIOSClipboard *) object;
  UIPasteboard *pasteboard;

  if (self->pasteboard == NULL)
    self->pasteboard = (__bridge_retained gpointer) [UIPasteboard generalPasteboard];

  pasteboard = gdk_ios_clipboard_get_pasteboard (self);
  self->last_change_count = pasteboard.changeCount;

  G_OBJECT_CLASS (gdk_ios_clipboard_parent_class)->constructed (object);
}

static void
gdk_ios_clipboard_finalize (GObject *object)
{
  GdkIOSClipboard *self = (GdkIOSClipboard *) object;

  g_clear_handle_id (&self->poll_source, g_source_remove);
  if (self->pasteboard != NULL)
    {
      UIPasteboard *pasteboard = (__bridge_transfer UIPasteboard *) self->pasteboard;
      self->pasteboard = NULL;
      (void) pasteboard;
    }

  G_OBJECT_CLASS (gdk_ios_clipboard_parent_class)->finalize (object);
}

static void
gdk_ios_clipboard_class_init (GdkIOSClipboardClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GdkClipboardClass *clipboard_class = GDK_CLIPBOARD_CLASS (klass);

  object_class->constructed = gdk_ios_clipboard_constructed;
  object_class->finalize = gdk_ios_clipboard_finalize;

  clipboard_class->claim = gdk_ios_clipboard_claim;
  clipboard_class->read_async = gdk_ios_clipboard_read_async;
  clipboard_class->read_finish = gdk_ios_clipboard_read_finish;
}

static void
gdk_ios_clipboard_init (GdkIOSClipboard *self)
{
}

GdkClipboard *
_gdk_ios_clipboard_new (GdkDisplay *display)
{
  GdkIOSClipboard *self;

  g_return_val_if_fail (GDK_IS_DISPLAY (display), NULL);

  self = g_object_new (GDK_TYPE_IOS_CLIPBOARD,
                       "display", display,
                       NULL);

  gdk_ios_clipboard_load_contents (self);
  self->poll_source = g_timeout_add (250,
                                     gdk_ios_clipboard_poll_cb,
                                     self);

  return GDK_CLIPBOARD (self);
}
