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

#ifdef GDK_RENDERING_VULKAN

#import <QuartzCore/CAMetalLayer.h>

#include "gdkiosmetalcontext-private.h"

#include "gdkiossurface-private.h"

/* The Metal context is the drawing context used by GSK's Metal renderer path.
 * iOS has no native Vulkan driver, so the context reaches Metal through
 * MoltenVK and is a GdkVulkanContext with a CAMetalLayer-backed surface
 * created via VK_EXT_metal_surface. It shares the draw context machinery
 * with GdkIOSVulkanContext, but keeps an explicit Metal entry point so that
 * GSK_RENDERER=metal and GSK_RENDERER=vulkan select distinct contexts and
 * the Metal layer can be validated before the swapchain is created. */
struct _GdkIOSMetalContext
{
  GdkIOSVulkanContext parent_instance;
};

struct _GdkIOSMetalContextClass
{
  GdkIOSVulkanContextClass parent_class;
};

G_DEFINE_TYPE (GdkIOSMetalContext, gdk_ios_metal_context, GDK_TYPE_IOS_VULKAN_CONTEXT)

static gboolean
gdk_ios_metal_context_surface_attach (GdkDrawContext  *context,
                                      GError         **error)
{
  GdkSurface *surface = gdk_draw_context_get_surface (context);
  gpointer layer = _gdk_ios_surface_get_metal_layer (GDK_IOS_SURFACE (surface));

  if (layer == NULL || ![(__bridge id) layer isKindOfClass:[CAMetalLayer class]])
    {
      g_set_error_literal (error, GDK_VULKAN_ERROR, GDK_VULKAN_ERROR_UNSUPPORTED,
                           "Failed to create a CAMetalLayer for the Metal context");
      return FALSE;
    }

  return GDK_DRAW_CONTEXT_CLASS (gdk_ios_metal_context_parent_class)->surface_attach (context, error);
}

static void
gdk_ios_metal_context_class_init (GdkIOSMetalContextClass *klass)
{
  GdkDrawContextClass *draw_context_class = GDK_DRAW_CONTEXT_CLASS (klass);

  draw_context_class->surface_attach = gdk_ios_metal_context_surface_attach;
}

static void
gdk_ios_metal_context_init (GdkIOSMetalContext *self)
{
}

#endif /* GDK_RENDERING_VULKAN */
