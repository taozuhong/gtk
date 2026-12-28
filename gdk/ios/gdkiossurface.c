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
#include "gdkconfig.h"

#import <QuartzCore/QuartzCore.h>
#import <UIKit/UIKit.h>
#ifdef GDK_RENDERING_VULKAN
#import <Metal/Metal.h>
#endif

#include "gdkdebugprivate.h"
#include "gdkframeclockidleprivate.h"

#include "gdkiosdisplay-private.h"
#include "gdkiosdrag-private.h"
#include "gdkiosevents-private.h"
#include "gdkiosinit-private.h"
#include "gdkiossurface-private.h"

G_DEFINE_TYPE (GdkIOSSurface, gdk_ios_surface, GDK_TYPE_SURFACE)

#ifdef GDK_RENDERING_VULKAN
/* UIView only hands out a Metal layer when +layerClass says so, and UIKit
 * rejects replacing the layer of an existing view. */
@interface GdkIOSMetalView : UIView
@end

@implementation GdkIOSMetalView

+ (Class)layerClass
{
  return [CAMetalLayer class];
}

@end
#endif

/* Every surface is a transparent container view with one subview per
 * presentation path: a UIImageView for the Cairo context and, when a GPU
 * context attaches, a Metal-backed view hosting a CAMetalLayer. */
void
_gdk_ios_surface_attach_layer (GdkIOSSurface *self)
{
  if (self->layer != NULL)
    return;

  UIView *container = [[UIView alloc] initWithFrame:CGRectZero];
  container.backgroundColor = [UIColor clearColor];
  container.opaque = NO;
  container.layer.anchorPoint = CGPointMake (0, 0);
  container.layer.contentsScale = self->scale;

  UIImageView *image_view = [[UIImageView alloc] initWithFrame:container.bounds];
  image_view.backgroundColor = [UIColor clearColor];
  image_view.opaque = NO;
  image_view.contentMode = UIViewContentModeScaleToFill;
  image_view.autoresizingMask =
      UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
  [container addSubview:image_view];

  self->view = (__bridge_retained gpointer) container;
  self->layer = (__bridge_retained gpointer) container.layer;
  self->image_view = (__bridge_retained gpointer) image_view;

  UIView *root = (__bridge UIView *) _gdk_ios_shell_get_root_view ();
  [root addSubview:container];
}

#ifdef GDK_RENDERING_VULKAN
gpointer
_gdk_ios_surface_get_metal_layer (GdkIOSSurface *self)
{
  UIView *container;

  if (self->layer == NULL)
    _gdk_ios_surface_attach_layer (self);

  container = (__bridge UIView *) self->view;

  if (self->metal_view == NULL)
    {
      GdkIOSMetalView *view = [[GdkIOSMetalView alloc] initWithFrame:container.bounds];
      CAMetalLayer *layer = (CAMetalLayer *) view.layer;
      id<MTLDevice> device = MTLCreateSystemDefaultDevice ();

      view.backgroundColor = [UIColor blackColor];
      view.opaque = YES;
      view.autoresizingMask =
          UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;

      layer.contentsScale = self->scale;
      layer.opaque = YES;
      layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
      layer.framebufferOnly = YES;
      if (device != nil)
        layer.device = device;

      [container insertSubview:view belowSubview:(__bridge UIView *) self->image_view];
      self->metal_view = (__bridge_retained gpointer) view;

      if (self->image_view != NULL)
        {
          UIImageView *image_view = (__bridge UIImageView *) self->image_view;
          image_view.hidden = YES;
        }
    }

  return (__bridge gpointer) ((__bridge UIView *) self->metal_view).layer;
}

void
_gdk_ios_surface_update_metal_layer (GdkIOSSurface *self,
                                     int width,
                                     int height,
                                     double scale)
{
  UIView *view;
  CAMetalLayer *layer;

  if (self->metal_view == NULL)
    return;

  view = (__bridge UIView *) self->metal_view;
  layer = (CAMetalLayer *) view.layer;

  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  view.frame = CGRectMake (0, 0, width, height);
  layer.contentsScale = scale;
  layer.drawableSize = CGSizeMake (MAX (width, 1) * scale,
                                   MAX (height, 1) * scale);
  [CATransaction commit];
}
#endif

void
_gdk_ios_surface_detach_layer (GdkIOSSurface *self)
{
  if (self->layer == NULL)
    return;

  UIView *container = (__bridge_transfer UIView *) self->view;
  CALayer *layer = (__bridge_transfer CALayer *) self->layer;
  UIImageView *image_view = self->image_view != NULL
      ? (__bridge_transfer UIImageView *) self->image_view
      : nil;
  UIView *metal_view = self->metal_view != NULL
      ? (__bridge_transfer UIView *) self->metal_view
      : nil;
  self->view = NULL;
  self->layer = NULL;
  self->image_view = NULL;
  self->metal_view = NULL;

  [image_view removeFromSuperview];
  [metal_view removeFromSuperview];
  [container removeFromSuperview];
  (void) layer;
}

void
_gdk_ios_surface_apply_frame (GdkIOSSurface *self,
                              int x,
                              int y,
                              int width,
                              int height)
{
  GdkSurface *surface = GDK_SURFACE (self);
  gboolean changed = (x != surface->x || y != surface->y ||
                      width != surface->width || height != surface->height);

  surface->x = x;
  surface->y = y;
  surface->width = width;
  surface->height = height;

  if (self->view != NULL)
    {
      UIView *container = (__bridge UIView *) self->view;
      CGRect frame = CGRectMake (x, y, width, height);

      if (!CGRectEqualToRect (container.frame, frame))
        {
          [CATransaction begin];
          [CATransaction setDisableActions:YES];
          container.frame = frame;
          [CATransaction commit];
        }
    }

#ifdef GDK_RENDERING_VULKAN
  _gdk_ios_surface_update_metal_layer (self, width, height, self->scale);
#endif

  /* Only kick GTK when the geometry actually changed: compute_size runs
   * this on every layout pass and unconditionally requesting another
   * layout would spin the layout loop forever. */
  if (changed)
    {
      _gdk_surface_update_size (surface);
      gdk_surface_invalidate_rect (surface, NULL);
      gdk_surface_request_layout (surface);
    }
}

static void
gdk_ios_surface_hide (GdkSurface *surface)
{
  GdkIOSSurface *self = GDK_IOS_SURFACE (surface);
  GdkIOSDisplay *display = GDK_IOS_DISPLAY (gdk_surface_get_display (surface));

  display->toplevels = g_list_remove (display->toplevels, self);
  display->popups = g_list_remove (display->popups, self);

  if (self->layer != NULL)
    {
      CALayer *layer = (__bridge CALayer *) self->layer;
      [CATransaction begin];
      [CATransaction setDisableActions:YES];
      layer.hidden = YES;
      [CATransaction commit];
    }

  gdk_surface_set_is_mapped (surface, FALSE);
}

static void
gdk_ios_surface_get_geometry (GdkSurface *surface,
                              int *x,
                              int *y,
                              int *width,
                              int *height)
{
  if (x)
    *x = surface->x;
  if (y)
    *y = surface->y;
  if (width)
    *width = surface->width;
  if (height)
    *height = surface->height;
}

static void
gdk_ios_surface_get_root_coords (GdkSurface *surface,
                                 int x,
                                 int y,
                                 int *root_x,
                                 int *root_y)
{
  if (root_x)
    *root_x = surface->x + x;
  if (root_y)
    *root_y = surface->y + y;
}

static gboolean
gdk_ios_surface_get_device_state (GdkSurface *surface,
                                  GdkDevice *device,
                                  double *x,
                                  double *y,
                                  GdkModifierType *mask)
{
  double root_x = 0;
  double root_y = 0;
  GdkModifierType state = 0;

  _gdk_ios_events_get_pointer_state (&root_x, &root_y, &state);

  if (x)
    *x = root_x - surface->x;
  if (y)
    *y = root_y - surface->y;
  if (mask)
    *mask = state;

  return TRUE;
}

static void
gdk_ios_surface_set_input_region (GdkSurface *surface,
                                  cairo_region_t *region)
{
}

static void
gdk_ios_surface_destroy (GdkSurface *surface,
                         gboolean foreign_destroy)
{
  GdkIOSSurface *self = GDK_IOS_SURFACE (surface);
  GdkIOSDisplay *display = GDK_IOS_DISPLAY (gdk_surface_get_display (surface));
  GdkFrameClock *clock = gdk_surface_get_frame_clock (surface);

  display->toplevels = g_list_remove (display->toplevels, self);
  display->popups = g_list_remove (display->popups, self);
  _gdk_ios_shell_forget_surface (self);
  _gdk_ios_events_forget_surface (self);
  _gdk_ios_surface_detach_layer (self);

  /* Every surface in this backend has its own idle frame clock, but common
   * code only disposes the clock for parentless surfaces (other backends
   * share the parent's clock for popups). Dispose it here when a popup has
   * its own clock so no clock source can outlive its surface. */
  if (clock != NULL && surface->parent != NULL)
    g_object_run_dispose (G_OBJECT (clock));
}

static double
gdk_ios_surface_get_scale (GdkSurface *surface)
{
  GdkIOSSurface *self = GDK_IOS_SURFACE (surface);

  return self->scale > 0 ? self->scale : 1.0;
}

static gboolean
gdk_ios_surface_compute_size (GdkSurface *surface)
{
  return FALSE;
}

static GdkDrag *
gdk_ios_surface_drag_begin (GdkSurface         *surface,
                            GdkDevice          *device,
                            GdkContentProvider *content,
                            GdkDragAction       actions,
                            double              dx,
                            double              dy)
{
  return _gdk_ios_surface_drag_begin (surface, device, content,
                                      actions, dx, dy);
}

static void
gdk_ios_surface_constructed (GObject *object)
{
  GdkIOSSurface *self = GDK_IOS_SURFACE (object);
  GdkSurface *surface = GDK_SURFACE (object);
  GdkFrameClock *frame_clock;

  self->scale = _gdk_ios_shell_get_scale ();
  frame_clock = _gdk_frame_clock_idle_new ();
  gdk_surface_set_frame_clock (surface, frame_clock);
  g_object_unref (frame_clock);

  G_OBJECT_CLASS (gdk_ios_surface_parent_class)->constructed (object);
}

static void
gdk_ios_surface_finalize (GObject *object)
{
  GdkIOSSurface *self = GDK_IOS_SURFACE (object);

  _gdk_ios_surface_detach_layer (self);

  G_OBJECT_CLASS (gdk_ios_surface_parent_class)->finalize (object);
}

static void
gdk_ios_surface_class_init (GdkIOSSurfaceClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GdkSurfaceClass *surface_class = GDK_SURFACE_CLASS (klass);

  object_class->constructed = gdk_ios_surface_constructed;
  object_class->finalize = gdk_ios_surface_finalize;

  surface_class->hide = gdk_ios_surface_hide;
  surface_class->get_geometry = gdk_ios_surface_get_geometry;
  surface_class->get_root_coords = gdk_ios_surface_get_root_coords;
  surface_class->get_device_state = gdk_ios_surface_get_device_state;
  surface_class->set_input_region = gdk_ios_surface_set_input_region;
  surface_class->destroy = gdk_ios_surface_destroy;
  surface_class->get_scale = gdk_ios_surface_get_scale;
  surface_class->compute_size = gdk_ios_surface_compute_size;
  surface_class->drag_begin = gdk_ios_surface_drag_begin;
}

static void
gdk_ios_surface_init (GdkIOSSurface *self)
{
}
