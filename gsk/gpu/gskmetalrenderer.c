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

#include "gskmetalrendererprivate.h"

#if defined(GDK_WINDOWING_IOS) && defined(GDK_RENDERING_VULKAN)

#include "gskgpurendererprivate.h"
#include "gskvulkanrendererprivate.h"

#include "gdk/ios/gdkiosmetalcontext-private.h"

struct _GskMetalRenderer
{
  GskVulkanRenderer parent_instance;
};

struct _GskMetalRendererClass
{
  GskVulkanRendererClass parent_class;
};

G_DEFINE_TYPE (GskMetalRenderer, gsk_metal_renderer, GSK_TYPE_VULKAN_RENDERER)

static GdkDrawContext *
gsk_metal_renderer_create_context (GskGpuRenderer       *renderer,
                                   GdkDisplay           *display,
                                   GdkSurface           *surface,
                                   GskGpuOptimizations  *supported,
                                   GError              **error)
{
  return gsk_vulkan_renderer_create_context_for_type (GSK_VULKAN_RENDERER (renderer),
                                                      display,
                                                      surface,
                                                      GDK_TYPE_IOS_METAL_CONTEXT,
                                                      supported,
                                                      error);
}

static void
gsk_metal_renderer_class_init (GskMetalRendererClass *klass)
{
  GskGpuRendererClass *gpu_renderer_class = GSK_GPU_RENDERER_CLASS (klass);

  gpu_renderer_class->create_context = gsk_metal_renderer_create_context;
}

static void
gsk_metal_renderer_init (GskMetalRenderer *self)
{
}

#endif /* GDK_WINDOWING_IOS && GDK_RENDERING_VULKAN */
