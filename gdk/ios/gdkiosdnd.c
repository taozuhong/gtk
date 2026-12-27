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
#include <pthread.h>

#include <glib/gi18n.h>

#include "gdkcontentformats.h"
#include "gdkcontentserializer.h"
#include "gdkdisplayprivate.h"
#include "gdkdragprivate.h"
#include "gdkdropprivate.h"
#include "gdksurfaceprivate.h"

#include "gdkiosdisplay-private.h"
#include "gdkiosdnd-private.h"
#include "gdkiosdrag-private.h"
#include "gdkiosdrop-private.h"
#include "gdkiossurface-private.h"

/* MIME types and Universal Type Identifiers don't share names; map the
 * subset that GTK transfers through the clipboard and drag-and-drop. */
static const struct {
  const char *mime;
  const char *uti;
} dnd_type_map[] = {
  { "text/plain;charset=utf-8", "public.utf8-plain-text" },
  { "text/plain", "public.plain-text" },
  { "text/html", "public.html" },
  { "text/uri-list", "public.url" },
  { "image/png", "public.png" },
  { "image/jpeg", "public.jpeg" },
};

static const char *
dnd_mime_for_uti (NSString *uti)
{
  for (guint i = 0; i < G_N_ELEMENTS (dnd_type_map); i++)
    {
      if ([uti isEqualToString:[NSString stringWithUTF8String:dnd_type_map[i].uti]])
        return dnd_type_map[i].mime;
    }

  return NULL;
}

gpointer
gdk_ios_dnd_uti_for_mime (const char *mime)
{
  for (guint i = 0; i < G_N_ELEMENTS (dnd_type_map); i++)
    {
      if (g_str_equal (mime, dnd_type_map[i].mime))
        return (__bridge gpointer) [NSString stringWithUTF8String:dnd_type_map[i].uti];
    }

  return NULL;
}

/* Keeps a GdkContentProvider alive for an NSItemProvider load handler that
 * may be called from an arbitrary dispatch queue. */
@interface GdkIOSContentHolder : NSObject
- (instancetype)initWithProvider:(GdkContentProvider *)provider;
- (GdkContentProvider *)provider;
@end

@implementation GdkIOSContentHolder
{
  GdkContentProvider *_provider;
}

- (instancetype)initWithProvider:(GdkContentProvider *)provider
{
  self = [super init];
  if (self != nil)
    _provider = g_object_ref (provider);

  return self;
}

- (void)dealloc
{
  g_clear_pointer (&_provider, g_object_unref);
}

- (GdkContentProvider *)provider
{
  return _provider;
}

@end

typedef struct
{
  GMutex mutex;
  GCond cond;
  gboolean done;
  gboolean success;
  GMemoryOutputStream *stream;
  GdkContentProvider *provider;
  const char *mime;
} GdkIOSSyncWrite;

static void
gdk_ios_sync_write_cb (GObject      *provider,
                       GAsyncResult *result,
                       gpointer      data)
{
  GdkIOSSyncWrite *job = data;
  GError *error = NULL;
  gboolean success;

  success = gdk_content_provider_write_mime_type_finish (GDK_CONTENT_PROVIDER (provider),
                                                         result,
                                                         &error);
  if (!success)
    {
      g_debug ("iOS DND provider write failed: %s", error->message);
      g_clear_error (&error);
    }

  g_mutex_lock (&job->mutex);
  job->success = success;
  job->done = TRUE;
  g_cond_signal (&job->cond);
  g_mutex_unlock (&job->mutex);
}

static gboolean
gdk_ios_sync_write_start (gpointer data)
{
  GdkIOSSyncWrite *job = data;

  gdk_content_provider_write_mime_type_async (job->provider,
                                              job->mime,
                                              G_OUTPUT_STREAM (job->stream),
                                              G_PRIORITY_DEFAULT,
                                              NULL,
                                              gdk_ios_sync_write_cb,
                                              job);
  return G_SOURCE_REMOVE;
}

/* Synchronously transfers one representation. NSItemProvider may invoke its
 * load handler off the main thread, where GDK's async provider needs the
 * main context to make progress. */
static GBytes *
gdk_ios_provider_write_bytes (GdkContentProvider *provider,
                              const char         *mime)
{
  GdkIOSSyncWrite job;
  gboolean on_main = (pthread_main_np () != 0);
  GBytes *bytes = NULL;

  g_mutex_init (&job.mutex);
  g_cond_init (&job.cond);
  job.done = FALSE;
  job.success = FALSE;
  job.stream = (GMemoryOutputStream *) g_memory_output_stream_new_resizable ();
  job.provider = g_object_ref (provider);
  job.mime = g_intern_string (mime);

  if (on_main)
    {
      gdk_ios_sync_write_start (&job);
      g_mutex_lock (&job.mutex);
      while (!job.done)
        {
          g_mutex_unlock (&job.mutex);
          g_main_context_iteration (NULL, TRUE);
          g_mutex_lock (&job.mutex);
        }
      g_mutex_unlock (&job.mutex);
    }
  else
    {
      g_main_context_invoke (NULL, gdk_ios_sync_write_start, &job);
      g_mutex_lock (&job.mutex);
      while (!job.done)
        g_cond_wait (&job.cond, &job.mutex);
      g_mutex_unlock (&job.mutex);
    }

  if (job.success && g_memory_output_stream_get_data_size (job.stream) > 0)
    {
      bytes = g_bytes_new (g_memory_output_stream_get_data (job.stream),
                           g_memory_output_stream_get_data_size (job.stream));
    }

  g_clear_object (&job.stream);
  g_clear_object (&job.provider);
  g_mutex_clear (&job.mutex);
  g_cond_clear (&job.cond);

  return bytes;
}

static gpointer dnd_drag_interaction;
static gpointer dnd_drop_interaction;
static GdkDrop *active_drop;

@interface GdkIOSDragDelegate : NSObject <UIDragInteractionDelegate>
@end

@interface GdkIOSDropDelegate : NSObject <UIDropInteractionDelegate>
@end

@implementation GdkIOSDragDelegate

- (NSArray<UIDragItem *> *)dragInteraction:(UIDragInteraction *)interaction
                itemsForBeginningSession:(id<UIDragSession>)session
{
  GdkDrag *drag = _gdk_ios_drag_get_current ();
  GdkContentProvider *provider;
  GdkContentFormats *formats;
  NSItemProvider *item_provider;
  NSMutableArray<UIDragItem *> *items;

  if (drag == NULL)
    return @[];

  provider = gdk_drag_get_content (drag);
  if (provider == NULL)
    return @[];

  formats = gdk_content_formats_union_serialize_mime_types (
      gdk_content_provider_ref_formats (provider));
  item_provider = [[NSItemProvider alloc] init];
  items = [NSMutableArray array];

  for (guint i = 0; i < G_N_ELEMENTS (dnd_type_map); i++)
    {
      NSString *uti = [NSString stringWithUTF8String:dnd_type_map[i].uti];
      const char *mime = dnd_type_map[i].mime;
      GdkIOSContentHolder *holder;

      if (!gdk_content_formats_contain_mime_type (formats, mime))
        continue;

      holder = [[GdkIOSContentHolder alloc] initWithProvider:provider];
      [item_provider registerDataRepresentationForTypeIdentifier:uti
                                                      visibility:NSItemProviderRepresentationVisibilityAll
                                                     loadHandler:^NSProgress *(void (^completionHandler)(NSData *, NSError *)) {
        GBytes *bytes = gdk_ios_provider_write_bytes (holder.provider,
                                                      g_intern_string (mime));
        NSData *data = nil;
        NSError *error = nil;

        if (bytes != NULL)
          {
            gsize size;
            const void *raw = g_bytes_get_data (bytes, &size);
            data = [NSData dataWithBytes:raw length:size];
            g_bytes_unref (bytes);
          }
        else
          {
            error = [NSError errorWithDomain:@"org.gtk.Demo4"
                                        code:1
                                    userInfo:nil];
          }

        completionHandler (data, error);
        return nil;
      }];
    }

  gdk_content_formats_unref (formats);

  if (item_provider.registeredTypeIdentifiers.count == 0)
    return @[];

  UIDragItem *item = [[UIDragItem alloc] initWithItemProvider:item_provider];
  [items addObject:item];

  return items;
}

@end

static GdkIOSSurface *
dnd_surface_at_point (CGPoint point,
                      double *local_x,
                      double *local_y)
{
  GdkIOSDisplay *display = gdk_ios_display_get_instance ();
  GdkIOSSurface *surface;
  double x;
  double y;

  if (display == NULL)
    return NULL;

  x = point.x;
  y = point.y;
  surface = _gdk_ios_display_surface_at (display, x, y, local_x, local_y);
  if (surface == NULL && display->toplevels != NULL)
    {
      surface = GDK_IOS_SURFACE (display->toplevels->data);
      if (local_x)
        *local_x = x - GDK_SURFACE (surface)->x;
      if (local_y)
        *local_y = y - GDK_SURFACE (surface)->y;
    }

  return surface;
}

static GdkContentFormats *
dnd_formats_from_session (id<UIDropSession> session)
{
  GPtrArray *mimes = g_ptr_array_new ();
  GdkContentFormats *formats;

  for (UIDragItem *item in session.items)
    {
      NSItemProvider *provider = item.itemProvider;

      for (NSString *uti in provider.registeredTypeIdentifiers)
        {
          const char *mime = dnd_mime_for_uti (uti);
          if (mime != NULL)
            g_ptr_array_add (mimes, (gpointer) mime);
        }
    }

  formats = gdk_content_formats_new ((const char **) mimes->pdata, mimes->len);
  g_ptr_array_free (mimes, TRUE);

  return formats;
}

@implementation GdkIOSDropDelegate

- (BOOL)dropInteraction:(UIDropInteraction *)interaction
       canHandleSession:(id<UIDropSession>)session
{
  GdkContentFormats *formats = dnd_formats_from_session (session);
  gsize n_mimes = 0;
  gboolean result;

  gdk_content_formats_get_mime_types (formats, &n_mimes);
  result = n_mimes > 0;

  gdk_content_formats_unref (formats);
  return result;
}

- (void)dropInteraction:(UIDropInteraction *)interaction
         sessionDidEnter:(id<UIDropSession>)session
{
  CGPoint point = [session locationInView:interaction.view];
  double local_x = 0;
  double local_y = 0;
  GdkIOSSurface *surface = dnd_surface_at_point (point, &local_x, &local_y);
  GdkIOSDisplay *display = gdk_ios_display_get_instance ();
  GdkContentFormats *formats;
  GdkDrag *drag = _gdk_ios_drag_get_current ();
  GdkDragAction actions;
  NSItemProvider *provider = nil;
  GdkDrop *drop;

  if (surface == NULL || display == NULL || display->seat == NULL)
    return;

  if (session.items.count > 0)
    provider = session.items.firstObject.itemProvider;

  formats = dnd_formats_from_session (session);
  actions = drag != NULL ? gdk_drag_get_actions (drag)
                         : (GDK_ACTION_COPY | GDK_ACTION_MOVE);
  drop = g_object_new (GDK_TYPE_IOS_DROP,
                       "actions", actions,
                       "device", gdk_seat_get_pointer (display->seat),
                       "drag", drag,
                       "formats", formats,
                       "surface", GDK_SURFACE (surface),
                       NULL);
  if (provider != nil)
    gdk_ios_drop_set_item_provider (drop, (__bridge gpointer) provider);

  gdk_content_formats_unref (formats);

  g_clear_object (&active_drop);
  active_drop = drop;
  gdk_drop_emit_enter_event (drop, TRUE, local_x, local_y, GDK_CURRENT_TIME);
}

- (UIDropProposal *)dropInteraction:(UIDropInteraction *)interaction
                   sessionDidUpdate:(id<UIDropSession>)session
{
  CGPoint point = [session locationInView:interaction.view];
  double local_x = 0;
  double local_y = 0;
  GdkIOSSurface *surface;
  UIDropOperation operation = UIDropOperationForbidden;

  if (active_drop == NULL)
    return [[UIDropProposal alloc] initWithDropOperation:UIDropOperationForbidden];

  surface = dnd_surface_at_point (point, &local_x, &local_y);
  if (surface != NULL &&
      GDK_SURFACE (surface) == gdk_drop_get_surface (active_drop))
    {
      gdk_drop_emit_motion_event (active_drop, TRUE,
                                  local_x, local_y, GDK_CURRENT_TIME);
    }

  if (gdk_ios_drop_get_possible_actions (active_drop) & GDK_ACTION_MOVE)
    operation = UIDropOperationMove;
  else if (gdk_ios_drop_get_possible_actions (active_drop) & GDK_ACTION_COPY)
    operation = UIDropOperationCopy;

  return [[UIDropProposal alloc] initWithDropOperation:operation];
}

- (void)dropInteraction:(UIDropInteraction *)interaction
          sessionDidExit:(id<UIDropSession>)session
{
  if (active_drop == NULL)
    return;

  gdk_drop_emit_leave_event (active_drop, TRUE, GDK_CURRENT_TIME);
}

- (void)dropInteraction:(UIDropInteraction *)interaction
        performDrop:(id<UIDropSession>)session
{
  CGPoint point = [session locationInView:interaction.view];
  double local_x = 0;
  double local_y = 0;

  if (active_drop != NULL)
    {
      GdkIOSSurface *surface = dnd_surface_at_point (point, &local_x, &local_y);

      if (surface != NULL)
        gdk_drop_emit_drop_event (active_drop, TRUE,
                                  local_x, local_y, GDK_CURRENT_TIME);
    }
}

- (void)dropInteraction:(UIDropInteraction *)interaction
        concludeDrop:(id<UIDropSession>)session
{
  g_clear_object (&active_drop);
}

@end

void
_gdk_ios_dnd_install (gpointer ui_view)
{
  UIView *view = (__bridge UIView *) ui_view;

  if (dnd_drag_interaction != NULL || view == nil)
    return;

  UIDragInteraction *drag_interaction =
      [[UIDragInteraction alloc] initWithDelegate:[[GdkIOSDragDelegate alloc] init]];
  UIDropInteraction *drop_interaction =
      [[UIDropInteraction alloc] initWithDelegate:[[GdkIOSDropDelegate alloc] init]];

  drag_interaction.enabled = YES;
  [view addInteraction:drag_interaction];
  [view addInteraction:drop_interaction];

  dnd_drag_interaction = (__bridge_retained gpointer) drag_interaction;
  dnd_drop_interaction = (__bridge_retained gpointer) drop_interaction;
}
