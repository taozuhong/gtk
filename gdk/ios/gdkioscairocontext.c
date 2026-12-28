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

#import <QuartzCore/QuartzCore.h>
#import <UIKit/UIKit.h>

#include <cairo.h>

#include "gdkioscairocontext-private.h"
#include "gdkiossurface-private.h"
#include "gdkiosutils-private.h"

struct _GdkIOSCairoContext
{
  GdkCairoContext parent_instance;
  cairo_surface_t *buffer;
  guint buffer_width;
  guint buffer_height;
};

struct _GdkIOSCairoContextClass
{
  GdkCairoContextClass parent_class;
};

G_DEFINE_TYPE (GdkIOSCairoContext, gdk_ios_cairo_context, GDK_TYPE_CAIRO_CONTEXT)

static void
gdk_ios_cairo_context_begin_frame (GdkDrawContext *draw_context,
                                   GdkDrawContextFrame *frame,
                                   gpointer context_data)
{
  GdkIOSCairoContext *self = GDK_IOS_CAIRO_CONTEXT (draw_context);
  GdkCairoContextFrame *cframe = (GdkCairoContextFrame *) frame;
  cairo_rectangle_int_t all;

  /* GTK only repaints the damaged region each frame, so the backing buffer
   * must persist across frames like the X11 window does. GSK's cairo
   * renderer clears the damage region before painting; on allocation the
   * whole frame needs to be marked damaged. */
  if (self->buffer == NULL ||
      self->buffer_width != frame->buffer_width ||
      self->buffer_height != frame->buffer_height)
    {
      g_clear_pointer (&self->buffer, cairo_surface_destroy);
      self->buffer = cairo_image_surface_create (CAIRO_FORMAT_ARGB32,
                                                 frame->buffer_width,
                                                 frame->buffer_height);
      cairo_surface_set_device_scale (self->buffer, 1.0, 1.0);
      self->buffer_width = frame->buffer_width;
      self->buffer_height = frame->buffer_height;

      all.x = 0;
      all.y = 0;
      all.width = frame->buffer_width;
      all.height = frame->buffer_height;
      cairo_region_t *region = cairo_region_create_rectangle (&all);
      gdk_draw_context_frame_add_damage (frame, region);
      cairo_region_destroy (region);
    }

  gdk_cairo_context_frame_set_surface (cframe,
                                       cairo_surface_reference (self->buffer));
  gdk_draw_context_frame_gpu_complete (frame, 0);
}

static void
gdk_ios_cairo_context_end_frame (GdkDrawContext *draw_context,
                                 GdkDrawContextFrame *frame,
                                 gpointer context_data)
{
  GdkCairoContextFrame *cframe = (GdkCairoContextFrame *) frame;
  GdkSurface *surface = gdk_draw_context_get_surface (draw_context);
  GdkIOSSurface *surface_impl = GDK_IOS_SURFACE (surface);
  cairo_surface_t *image_surface = gdk_cairo_context_frame_get_surface (cframe);

  if (image_surface != NULL && surface_impl->image_view != NULL)
    {
      double scale = gdk_surface_get_scale (surface);
      CGImageRef image = _gdk_ios_utils_create_cg_image (image_surface);

      if (image != NULL)
        {
          UIImageView *view = (__bridge UIImageView *) surface_impl->image_view;
          UIImage *ui_image = [UIImage imageWithCGImage:image
                                                  scale:scale
                                            orientation:UIImageOrientationUp];
          CGImageRelease (image);

          [CATransaction begin];
          [CATransaction setDisableActions:YES];
          view.image = ui_image;
          [CATransaction commit];
        }
    }

  gdk_cairo_context_frame_set_surface (cframe, NULL);
}

static void
gdk_ios_cairo_context_surface_resized (GdkDrawContext *draw_context)
{
  GdkIOSCairoContext *self = GDK_IOS_CAIRO_CONTEXT (draw_context);

  /* Next begin_frame() reallocates the buffer and forces a full repaint. */
  g_clear_pointer (&self->buffer, cairo_surface_destroy);
  self->buffer_width = 0;
  self->buffer_height = 0;
}

static void
gdk_ios_cairo_context_finalize (GObject *object)
{
  GdkIOSCairoContext *self = GDK_IOS_CAIRO_CONTEXT (object);

  g_clear_pointer (&self->buffer, cairo_surface_destroy);

  G_OBJECT_CLASS (gdk_ios_cairo_context_parent_class)->finalize (object);
}

static void
gdk_ios_cairo_context_class_init (GdkIOSCairoContextClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GdkDrawContextClass *draw_context_class = GDK_DRAW_CONTEXT_CLASS (klass);

  object_class->finalize = gdk_ios_cairo_context_finalize;

  draw_context_class->begin_frame = gdk_ios_cairo_context_begin_frame;
  draw_context_class->end_frame = gdk_ios_cairo_context_end_frame;
  draw_context_class->surface_resized = gdk_ios_cairo_context_surface_resized;
}

static void
gdk_ios_cairo_context_init (GdkIOSCairoContext *self)
{
}
